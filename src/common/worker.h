#ifndef WORKER_H
#define WORKER_H

#include "types.h"
#include "../buffer.h"
#include <stdatomic.h>

typedef struct {
    size_t thread_id;

    const ThreadConfig *config;

    Buffer **buffers;
    size_t buffer_count;

    const atomic_bool *stop;
} WorkerContext;

#endif