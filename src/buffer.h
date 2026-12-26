#ifndef BUFFER_H
#define BUFFER_H

#include "common/types.h"
#include <stdatomic.h>

/* Tamponun iç yapısı buffer.c içerisinde tanımlanacaktır. */
typedef struct Buffer Buffer;

Buffer *buffer_create(const BufferConfig *config, size_t id);

void buffer_destroy(Buffer *buffer);

int buffer_push(Buffer *buffer, int value,
                size_t thread_id, const atomic_bool *stop);

int buffer_pop(Buffer *buffer, int *value,
               size_t thread_id, const atomic_bool *stop);

/* Yukarıdaki işlemlerin olay kaydı yapan biçimleri. event ("PRODUCED",
 * "CONSUMED" vb.) mutex tutulurken loglanır; bu nedenle günlükteki sıra
 * tamponda gerçekleşen sırayla aynıdır. event NULL ise kayıt yapılmaz. */
int buffer_push_event(Buffer *buffer, int value, size_t thread_id,
                      const atomic_bool *stop, const char *event);

int buffer_pop_event(Buffer *buffer, int *value, size_t thread_id,
                     const atomic_bool *stop, const char *event);

/* Dolu/boş kontrolleri: o anki durumu mutex altında okur.
 * Ekleme/çıkarma kararı bunlara değil semaforlara dayanır; çünkü sonuç,
 * fonksiyon döndükten sonra başka bir işçi tarafından değiştirilebilir. */
bool buffer_is_full(Buffer *buffer);
bool buffer_is_empty(Buffer *buffer);

/* İzleyici bu fonksiyonu kullanmaz; kapanıştan sonra güvenli sayım. */
size_t buffer_count(Buffer *buffer);

/* Yalnızca kontrollü deadlock deneyinde kullanılır. */
int buffer_deadlock_probe(Buffer *first, Buffer *second, size_t thread_id,
                          atomic_uint *ready, const atomic_bool *stop);

#endif
