#include "sync.h"
#include "core_events.h"

#include <errno.h>
#include <time.h>

/* Zaman sınırlı semafor beklemesi; durdurma gelince çıkılır. */
int sync_wait(sem_t *sem, const atomic_bool *stop)
{
    if (sem == NULL || stop == NULL)
        return EINVAL;

    while (!atomic_load(stop)) {
        struct timespec deadline;
        if (clock_gettime(CLOCK_REALTIME, &deadline) != 0)
            return errno;
        deadline.tv_nsec += 10000000L;
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000L;
        }
        if (sem_timedwait(sem, &deadline) == 0)
            return 0;
        if (errno != ETIMEDOUT && errno != EINTR)
            return errno;
    }
    return ECANCELED;
}

/* Bekleme metriği yalnızca gerçekten bloke olunan olay için kaydedilir. */
int sync_wait_buffer(sem_t *sem, size_t thread_id, size_t resource_id,
                     WaitReason reason, const atomic_bool *stop)
{
    if (sem == NULL || stop == NULL)
        return EINVAL;
    if (atomic_load(stop))
        return ECANCELED;

    int rc;
    do {
        rc = sem_trywait(sem);
    } while (rc == -1 && errno == EINTR && !atomic_load(stop));
    if (rc == 0)
        return 0;
    if (errno != EAGAIN && errno != EINTR)
        return errno;
    if (atomic_load(stop))
        return ECANCELED;

    uint64_t start = monotonic_time_ns();
    char name[MAX_NAME_LENGTH], resource[LOG_RESOURCE_LENGTH];
    core_thread_name(thread_id, name, sizeof(name));
    core_resource_name(resource_id, resource, sizeof(resource));
    core_state(thread_id, THREAD_BLOCKED, reason, resource_id);
    core_log(name, "WAIT buffer %s reason=%s", resource,
             reason == WAIT_BUFFER_EMPTY ? "empty" : "full");
    rc = sync_wait(sem, stop);
    core_wait(thread_id, monotonic_time_ns() - start);
    core_state(thread_id, THREAD_RUNNING, WAIT_NONE, NO_BUFFER);
    return rc;
}

/* Mutex üzerinde sonsuz bloklanmak yerine kısa aralıklarla denenir.
 * İzleme modülü gerçek mutex sahipliğini aynı işlemde günceller. */
int sync_lock(pthread_mutex_t *mutex, size_t thread_id,
              size_t resource_id, const atomic_bool *stop)
{
    if (mutex == NULL || stop == NULL)
        return EINVAL;
    int rc = ECANCELED;
    bool waiting = false;
    uint64_t start = 0;
    char name[MAX_NAME_LENGTH], resource[LOG_RESOURCE_LENGTH];
    core_thread_name(thread_id, name, sizeof(name));
    core_resource_name(resource_id, resource, sizeof(resource));

    while (!atomic_load(stop)) {
        rc = core_trylock(mutex, thread_id, resource_id);
        if (rc == 0) {
            if (waiting)
                core_wait(thread_id, monotonic_time_ns() - start);
            core_state(thread_id, THREAD_RUNNING, WAIT_NONE, NO_BUFFER);
            core_log(name, "MUTEX %s acquired", resource);
            if (atomic_load(stop)) {
                int unlock_rc = sync_unlock(mutex, thread_id, resource_id);
                return unlock_rc == 0 ? ECANCELED : unlock_rc;
            }
            return 0;
        }
        if (rc != EBUSY)
            break;
        if (!waiting) {
            waiting = true;
            start = monotonic_time_ns();
            core_state(thread_id, THREAD_BLOCKED, WAIT_MUTEX, resource_id);
            core_log(name, "WAIT mutex %s", resource);
        }
        sleep_ms(1);
        rc = ECANCELED;
    }

    if (waiting) {
        core_wait(thread_id, monotonic_time_ns() - start);
        core_state(thread_id, THREAD_RUNNING, WAIT_NONE, NO_BUFFER);
    }
    return rc;
}

/* "released" satırı kilit bırakılmadan hemen önce yazılır. Sonra yazılsaydı
 * başka bir işçinin "acquired" satırı araya girebilir ve günlükte aynı
 * mutex iki işçideymiş gibi görünürdü. */
int sync_unlock(pthread_mutex_t *mutex, size_t thread_id, size_t resource_id)
{
    if (mutex == NULL)
        return EINVAL;
    char name[MAX_NAME_LENGTH], resource[LOG_RESOURCE_LENGTH];
    core_thread_name(thread_id, name, sizeof(name));
    core_resource_name(resource_id, resource, sizeof(resource));
    core_log(name, "MUTEX %s released", resource);
    int rc = core_unlock(mutex, thread_id, resource_id);
    if (rc != 0)
        core_log(name, "ERROR: MUTEX %s could not be released (%d)", resource, rc);
    return rc;
}
