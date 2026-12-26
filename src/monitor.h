#ifndef MONITOR_H
#define MONITOR_H

#include "common/types.h"
#include <pthread.h>

#define NO_THREAD SIZE_MAX

/* İş parçacığının bekleme nedenleri */
typedef enum {
    WAIT_NONE,
    WAIT_MUTEX,
    WAIT_BUFFER_EMPTY,
    WAIT_BUFFER_FULL
} WaitReason;

/* İş parçacığının izleme bilgileri */
typedef struct {
    ThreadState state;
    WaitReason reason;
    size_t resource_id;
    uint64_t epoch;         /* Durum her değiştiğinde bir artar */
} ThreadObservation;

int monitor_init(size_t thread_count,
                 size_t resource_count);

void monitor_destroy(void);

void monitor_set_state(size_t thread_id,
                       ThreadState state,
                       WaitReason reason,
                       size_t resource_id);

int monitor_try_acquire(pthread_mutex_t *mutex,
                        size_t thread_id,
                        size_t resource_id);

int monitor_release(pthread_mutex_t *mutex,
                    size_t thread_id,
                    size_t resource_id);

int monitor_snapshot(ThreadObservation *threads,
                     size_t *resource_owners);

#endif
