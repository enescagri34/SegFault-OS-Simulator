#include "consumer.h"
#include "core_events.h"
#include <errno.h>

/* Normal tüketici ve aktarıcı aynı çalışma döngüsünü kullanır. */
void *consumer_run(void *arg)
{
    WorkerContext *ctx = arg;
    if (ctx == NULL)
        return NULL;
    if (ctx->config == NULL || ctx->buffers == NULL || ctx->stop == NULL ||
        ctx->config->input_buffer >= ctx->buffer_count ||
        ctx->config->interval_ms == 0 ||
        ctx->buffers[ctx->config->input_buffer] == NULL ||
        (ctx->config->type != THREAD_CONSUMER &&
         ctx->config->type != THREAD_TRANSFORMER)) {
        worker_finish(ctx, EINVAL);
        return NULL;
    }

    const ThreadConfig *config = ctx->config;
    const bool transformer = config->type == THREAD_TRANSFORMER;
    Buffer *input = ctx->buffers[config->input_buffer];
    Buffer *output = NULL;
    if (transformer) {
        if (config->output_buffer >= ctx->buffer_count ||
            ctx->buffers[config->output_buffer] == NULL) {
            worker_finish(ctx, EINVAL);
            return NULL;
        }
        output = ctx->buffers[config->output_buffer];
    }

    core_state(ctx->thread_id, THREAD_RUNNING, WAIT_NONE, NO_BUFFER);
    int rc = 0;
    /* Yalnızca özel deneyde, iki aktarıcı zıt sırada kilit alır. */
    if (ctx->deadlock_ready != NULL) {
        rc = buffer_deadlock_probe(input, output, ctx->thread_id,
                                   ctx->deadlock_ready, ctx->stop);
        if (rc != 0) {
            worker_finish(ctx, rc);
            return NULL;
        }
    }

    while (!atomic_load(ctx->stop)) {
        int value;
        rc = buffer_pop(input, &value, ctx->thread_id, ctx->stop);
        if (rc != 0)
            break;

        ctx->consumed++;
        core_consumption(ctx->thread_id, !transformer);
        core_log(config->name, "CONSUMED %d <- buffer %zu",
                 value, config->input_buffer);

        /* İşleme sırasında hiçbir tampon mutex'i tutulmaz. */
        if (!worker_delay(ctx))
            break;

        if (transformer) {
            rc = buffer_push(output, value, ctx->thread_id, ctx->stop);
            if (rc != 0)
                break;
            ctx->transferred++;
            core_log(config->name, "TRANSFERRED %d -> buffer %zu",
                     value, config->output_buffer);
        }
    }

    worker_finish(ctx, rc);
    return NULL;
}
