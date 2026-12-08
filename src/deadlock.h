#ifndef DEADLOCK_H
#define DEADLOCK_H

#include <stddef.h>
#include <stdatomic.h>

typedef struct {
    size_t thread_count;
    size_t resource_count;
    unsigned int check_interval_ms;
    const atomic_bool *stop;
} DeadlockContext;

/* Kilitlenme kontrolü yapan izleyici thread */
void *deadlock_run(void *arg);

#endif