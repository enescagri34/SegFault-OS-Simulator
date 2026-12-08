
#include "sync.h"

#include <errno.h>
#include <time.h>

/* Simülasyonun durdurulmasına izin veren
 * zaman sınırlı semafor bekleme işlemi.
 */
int sync_wait(sem_t *sem, const atomic_bool *stop)
{
    if (sem == NULL || stop == NULL) {
        return EINVAL;
    }

    while (!atomic_load(stop)) {
        struct timespec deadline;

        if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) {
            return errno;
        }

        /* Maksimum 10 milisaniyelik bekleme aralığı. */
        deadline.tv_nsec += 10000000L;

        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000L;
        }

        if (sem_timedwait(sem, &deadline) == 0) {
            return 0;
        }

        /* Zaman aşımı veya kesinti durumunda tekrar dene. */
        if (errno == ETIMEDOUT || errno == EINTR) {
            continue;
        }

        return errno;
    }

    return ECANCELED;
}

