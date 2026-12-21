#include "common/worker.h"
#include "core_events.h"
#include <errno.h>
#include <string.h>

/* Uzun yapılandırılmış aralıklar kapanışı geciktirmesin. */
bool worker_delay(WorkerContext *ctx)
{
    unsigned int left = ctx->config->interval_ms;
    while (left > 0 && !atomic_load(ctx->stop)) {
        unsigned int step = left > 10 ? 10 : left;
        sleep_ms(step);
        left -= step;
    }
    return !atomic_load(ctx->stop);
}

/* Hatalı bir işçi diğer işçileri de güvenli biçimde durdurur. */
void worker_finish(WorkerContext *ctx, int rc)
{
    if (ctx == NULL)
        return;
    if (rc == ECANCELED)
        rc = 0;
    ctx->result = rc;
    if (rc != 0 && ctx->stop != NULL) {
        if (ctx->config != NULL)
            core_log(ctx->config->name, "ERROR: %s", strerror(rc));
        atomic_store(ctx->stop, true);
    }
    core_state(ctx->thread_id, THREAD_TERMINATED, WAIT_NONE, NO_BUFFER);
}
