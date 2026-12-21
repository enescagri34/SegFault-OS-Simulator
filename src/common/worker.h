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

    atomic_bool *stop;

    /* Sadece işçinin yazdığı, join sonrasında okunan sonuçlar. */
    int result;
    uint64_t produced;
    uint64_t consumed;
    uint64_t transferred;

    /* Yalnızca kontrollü deneyde seçilen iki aktarıcı için. */
    atomic_uint *deadlock_ready;
} WorkerContext;

bool worker_delay(WorkerContext *ctx);
void worker_finish(WorkerContext *ctx, int rc);

#endif
