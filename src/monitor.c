#include "monitor.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* Sahiplik tablosu ve durumlar aynı kilit altında güncellenir. */
static pthread_mutex_t guard = PTHREAD_MUTEX_INITIALIZER;
static ThreadObservation *states;
static size_t *owners;
static size_t nthreads, nresources;

int monitor_init(size_t thread_count, size_t resource_count)
{
    if (!thread_count || !resource_count) return EINVAL;
    pthread_mutex_lock(&guard);
    if (states || owners) { pthread_mutex_unlock(&guard); return EBUSY; }
    states = calloc(thread_count, sizeof(*states));
    owners = calloc(resource_count, sizeof(*owners));
    if (!states || !owners) {
        free(states); free(owners); states = NULL; owners = NULL;
        pthread_mutex_unlock(&guard); return ENOMEM;
    }
    nthreads = thread_count; nresources = resource_count;
    for (size_t i = 0; i < nthreads; ++i)
        states[i] = (ThreadObservation){THREAD_CREATED, WAIT_NONE, NO_BUFFER};
    for (size_t i = 0; i < nresources; ++i) owners[i] = NO_THREAD;
    pthread_mutex_unlock(&guard);
    return 0;
}

void monitor_destroy(void)
{
    pthread_mutex_lock(&guard);
    free(states); free(owners);
    states = NULL; owners = NULL; nthreads = nresources = 0;
    pthread_mutex_unlock(&guard);
}

void monitor_set_state(size_t id, ThreadState state, WaitReason reason, size_t resource)
{
    pthread_mutex_lock(&guard);
    if (id < nthreads)
        states[id] = (ThreadObservation){state, reason, resource};
    pthread_mutex_unlock(&guard);
}

/* trylock bloklanmadığı için guard altında güvenle denenebilir. */
int monitor_try_acquire(pthread_mutex_t *mutex, size_t id, size_t resource)
{
    if (!mutex) return EINVAL;
    pthread_mutex_lock(&guard);
    int rc = EINVAL;
    if (id < nthreads && resource < nresources) {
        rc = pthread_mutex_trylock(mutex);
        if (!rc) {
            owners[resource] = id;
            states[id] = (ThreadObservation){THREAD_RUNNING, WAIT_NONE, NO_BUFFER};
        } else if (rc == EBUSY)
            states[id] = (ThreadObservation){THREAD_BLOCKED, WAIT_MUTEX, resource};
    }
    pthread_mutex_unlock(&guard);
    return rc;
}

int monitor_release(pthread_mutex_t *mutex, size_t id, size_t resource)
{
    if (!mutex) return EINVAL;
    pthread_mutex_lock(&guard);
    int rc = EINVAL;
    if (id < nthreads && resource < nresources) {
        rc = EPERM;
        if (owners[resource] == id) {
            rc = pthread_mutex_unlock(mutex);
            if (!rc) owners[resource] = NO_THREAD;
        }
    }
    pthread_mutex_unlock(&guard);
    return rc;
}

int monitor_snapshot(ThreadObservation *threads, size_t *resource_owners)
{
    if (!threads || !resource_owners) return EINVAL;
    pthread_mutex_lock(&guard);
    int rc = EINVAL;
    if (states && owners) {
        memcpy(threads, states, nthreads * sizeof(*states));
        memcpy(resource_owners, owners, nresources * sizeof(*owners));
        rc = 0;
    }
    pthread_mutex_unlock(&guard);
    return rc;
}
