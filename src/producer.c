#include "producer.h"
#include "core_events.h"
#include <errno.h>
#include <limits.h>

/* Üretici, her yapılandırılmış aralıkta bir tamsayı üretir. */
void *producer_run(void *arg)
{
    WorkerContext *ctx = arg;
    if (ctx == NULL)
        return NULL;
    if (ctx->config == NULL || ctx->buffers == NULL || ctx->stop == NULL ||
        ctx->config->type != THREAD_PRODUCER ||
        ctx->config->output_buffer >= ctx->buffer_count ||
        ctx->config->interval_ms == 0 ||
        ctx->buffers[ctx->config->output_buffer] == NULL) {
        worker_finish(ctx, EINVAL);
        return NULL;
    }

    const ThreadConfig *config = ctx->config;
    Buffer *output = ctx->buffers[config->output_buffer];
    core_state(ctx->thread_id, THREAD_RUNNING, WAIT_NONE, NO_BUFFER);
    int value = 1;
    int rc = 0;
    while (worker_delay(ctx)) {
        rc = buffer_push(output, value, ctx->thread_id, ctx->stop);
        if (rc != 0)
            break;
        ctx->produced++;
        core_production(ctx->thread_id);
        core_log(config->name, "PRODUCED %d -> buffer %zu",
                 value, config->output_buffer);
        /* Tamsayı taşmasını önle. */
        value = value == INT_MAX ? 1 : value + 1;
    }

    worker_finish(ctx, rc);
    return NULL;
}
