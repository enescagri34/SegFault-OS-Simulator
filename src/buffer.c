#include "buffer.h"

#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>
#include <limits.h>

#include "sync.h"
#include "core_events.h"
#include "common/utils.h"
#include <errno.h>

/* Dairesel tamponun iç veri yapısı */
struct Buffer {
    size_t id;
    char name[MAX_NAME_LENGTH];

    int *data;

    size_t capacity;
    size_t head;
    size_t tail;
    size_t count;

    pthread_mutex_t mutex;

    sem_t empty;
    sem_t full;
};

/* Verilen yapılandırmaya göre yeni tampon oluşturur. */
Buffer *buffer_create(const BufferConfig *config, size_t id)
{
    if (config == NULL ||
        config->capacity == 0 ||
        config->capacity > SEM_VALUE_MAX ||
        config->capacity > SIZE_MAX / sizeof(int)) {
        return NULL;
    }

    Buffer *buffer = calloc(1, sizeof(Buffer));

    if (buffer == NULL) {
        return NULL;
    }

    /* Tampon için dinamik bellek ayır. */
    buffer->data = calloc(config->capacity, sizeof(int));

    if (buffer->data == NULL) {
        free(buffer);
        return NULL;
    }

    buffer->id = id;
    buffer->capacity = config->capacity;

    strncpy(buffer->name, config->name,
            MAX_NAME_LENGTH - 1);

    buffer->head = 0;
    buffer->tail = 0;
    buffer->count = 0;

    /* Kritik bölgeyi koruyacak mutex oluştur. */
    if (pthread_mutex_init(&buffer->mutex, NULL) != 0) {
        free(buffer->data);
        free(buffer);
        return NULL;
    }

    /* Başlangıçta tüm hücreler boştur. */
    if (sem_init(&buffer->empty, 0,
                 (unsigned int)buffer->capacity) != 0) {
        pthread_mutex_destroy(&buffer->mutex);
        free(buffer->data);
        free(buffer);
        return NULL;
    }

    /* Başlangıçta dolu hücre bulunmaz. */
    if (sem_init(&buffer->full, 0, 0) != 0) {
        sem_destroy(&buffer->empty);
        pthread_mutex_destroy(&buffer->mutex);
        free(buffer->data);
        free(buffer);
        return NULL;
    }

    return buffer;
}

/* Tampona ait tüm kaynakları serbest bırakır.
 * Yalnızca ilgili thread'ler sonlandırıldıktan sonra çağrılır.
 */
void buffer_destroy(Buffer *buffer)
{
    if (buffer == NULL) {
        return;
    }

    sem_destroy(&buffer->empty);
    sem_destroy(&buffer->full);

    pthread_mutex_destroy(&buffer->mutex);

    free(buffer->data);
    free(buffer);
}

/* Tampondaki mevcut veri sayısını güvenli biçimde döndürür. */
size_t buffer_count(Buffer *buffer)
{
    if (buffer == NULL) {
        return 0;
    }

    pthread_mutex_lock(&buffer->mutex);

    size_t count = buffer->count;

    pthread_mutex_unlock(&buffer->mutex);

    return count;
}

/* Tamponda boş hücre kalmadıysa true döndürür. */
bool buffer_is_full(Buffer *buffer)
{
    return buffer != NULL && buffer_count(buffer) == buffer->capacity;
}

/* Tamponda tüketilecek veri yoksa true döndürür. */
bool buffer_is_empty(Buffer *buffer)
{
    return buffer_count(buffer) == 0;
}

/* Üretim/tüketim olayını kaydeder; buffer->mutex tutulurken çağrılır. */
static void log_item(const Buffer *buffer, size_t thread_id,
                     const char *event, const char *direction, int value)
{
    if (event == NULL)
        return;
    char name[MAX_NAME_LENGTH];
    core_thread_name(thread_id, name, sizeof(name));
    core_log(name, "%s %d %s buffer %s", event, value, direction, buffer->name);
    /* Çekirdek derlemesinde loglama kapalıdır; uyarıları önle. */
    (void)buffer;
    (void)direction;
    (void)value;
}

int buffer_push(Buffer *buffer, int value,
                size_t thread_id, const atomic_bool *stop)
{
    return buffer_push_event(buffer, value, thread_id, stop, NULL);
}

int buffer_pop(Buffer *buffer, int *value,
               size_t thread_id, const atomic_bool *stop)
{
    return buffer_pop_event(buffer, value, thread_id, stop, NULL);
}

/* Tampona yeni bir tamsayı ekler. */
int buffer_push_event(Buffer *buffer, int value, size_t thread_id,
                      const atomic_bool *stop, const char *event)
{
    if (buffer == NULL || stop == NULL) {
        return EINVAL;
    }

    /* Tamponda boş hücre bulunmasını bekle. */
    int result = sync_wait_buffer(&buffer->empty, thread_id, buffer->id,
                                  WAIT_BUFFER_FULL, stop);

    if (result != 0) {
        return result;
    }

    /* Kritik bölgeye giriş. */
    result = sync_lock(&buffer->mutex, thread_id, buffer->id, stop);

    if (result != 0) {
        sem_post(&buffer->empty);
        return result;
    }

    /* Simülasyon durdurulduysa ayrılan hücreyi iade et. */
    if (atomic_load(stop)) {
        sync_unlock(&buffer->mutex, thread_id, buffer->id);
        sem_post(&buffer->empty);
        return ECANCELED;
    }

    /* Veriyi dairesel tampona ekle. */
    buffer->data[buffer->tail] = value;

    buffer->tail =
        (buffer->tail + 1) % buffer->capacity;

    buffer->count++;

    /* Öğe tüketiciye görünür olmadan önce kaydedilir. */
    log_item(buffer, thread_id, event, "->", value);

    /* Kritik bölgeden çıkış. */
    result = sync_unlock(&buffer->mutex, thread_id, buffer->id);

    /* Tüketicilere yeni bir veri olduğunu bildir. */
    if (sem_post(&buffer->full) != 0) {
        return errno;
    }

    return result;
}

/* Tampondaki en eski tamsayıyı çıkarır. */
int buffer_pop_event(Buffer *buffer, int *value, size_t thread_id,
                     const atomic_bool *stop, const char *event)
{
    if (buffer == NULL || value == NULL || stop == NULL) {
        return EINVAL;
    }

    /* Tamponda tüketilecek veri bulunmasını bekle. */
    int result = sync_wait_buffer(&buffer->full, thread_id, buffer->id,
                                  WAIT_BUFFER_EMPTY, stop);

    if (result != 0) {
        return result;
    }

    /* Kritik bölgeye giriş. */
    result = sync_lock(&buffer->mutex, thread_id, buffer->id, stop);

    if (result != 0) {
        sem_post(&buffer->full);
        return result;
    }

    /* Simülasyon durdurulduysa ayrılan veriyi iade et. */
    if (atomic_load(stop)) {
        sync_unlock(&buffer->mutex, thread_id, buffer->id);
        sem_post(&buffer->full);
        return ECANCELED;
    }

    /* Tampondaki en eski veriyi al. */
    *value = buffer->data[buffer->head];

    buffer->head =
        (buffer->head + 1) % buffer->capacity;

    buffer->count--;

    log_item(buffer, thread_id, event, "<-", *value);

    /* Kritik bölgeden çıkış. */
    result = sync_unlock(&buffer->mutex, thread_id, buffer->id);

    /* Üreticilere boş hücre oluştuğunu bildir. */
    if (sem_post(&buffer->empty) != 0) {
        return errno;
    }

    return result;
}

/* Deney 3: iki gerçek tampon mutex'ini ters sırada al.
 * İki işçi ilk kilitlerini almadan ikinci kilide geçmez.
 * Stop sinyali geldiğinde çevrim çözülür ve kilitler bırakılır. */
int buffer_deadlock_probe(Buffer *first, Buffer *second, size_t thread_id,
                          atomic_uint *ready, const atomic_bool *stop)
{
    if (first == NULL || second == NULL || first == second ||
        ready == NULL || stop == NULL)
        return EINVAL;

    int rc = sync_lock(&first->mutex, thread_id, first->id, stop);
    if (rc != 0)
        return rc;

    atomic_fetch_add(ready, 1);
    while (atomic_load(ready) < 2 && !atomic_load(stop))
        sleep_ms(1);

    rc = sync_lock(&second->mutex, thread_id, second->id, stop);
    if (rc == 0)
        rc = sync_unlock(&second->mutex, thread_id, second->id);

    int unlock_rc = sync_unlock(&first->mutex, thread_id, first->id);
    return unlock_rc != 0 ? unlock_rc : rc;
}
