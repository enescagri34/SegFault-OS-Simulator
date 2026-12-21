#ifndef SYNC_H
#define SYNC_H

#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stddef.h>
#include "monitor.h"

/* İzlenebilir mutex işlemleri */
int sync_lock(pthread_mutex_t *mutex,
              size_t thread_id,
              size_t resource_id,
              const atomic_bool *stop);

int sync_unlock(pthread_mutex_t *mutex,
                size_t thread_id,
                size_t resource_id);

/* Güvenli biçimde durdurulabilir semafor beklemesi */
int sync_wait(sem_t *sem, const atomic_bool *stop);

/* Tampon bekleme nedenini ve süresini izler. */
int sync_wait_buffer(sem_t *sem, size_t thread_id, size_t resource_id,
                     WaitReason reason, const atomic_bool *stop);

#endif
