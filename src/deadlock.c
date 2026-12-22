#include "deadlock.h"
#include "monitor.h"
#include "metrics.h"
#include "logger.h"
#include "common/utils.h"
#include <stdio.h>
#include <stdlib.h>

/* Tek mutex bekleyen işçinin Wait-for Graph üzerinde en fazla bir çıkış kenarı vardır.
 * Kapasite beklemesi mutex sahipliği kenarı değildir. Eski çevrimler tekrar sayılmaz. */
static void inspect(size_t n, size_t nr, const ThreadObservation *obs,
                    const size_t *owners, size_t *edges, size_t *prev,
                    size_t *current, unsigned char *color)
{
    for (size_t i = 0; i < n; ++i) {
        edges[i] = current[i] = NO_THREAD;
        color[i] = 0;
        if (obs[i].state == THREAD_BLOCKED && obs[i].reason == WAIT_MUTEX &&
            obs[i].resource_id < nr && owners[obs[i].resource_id] < n)
            edges[i] = owners[obs[i].resource_id];
    }
    for (size_t root = 0; root < n; ++root) {
        if (color[root]) continue;
        size_t node = root;
        while (node < n && color[node] == 0) {
            color[node] = 1;
            node = edges[node];
        }
        if (node < n && color[node] == 1) {
            size_t p = node;
            bool is_new = false;
            do {
                current[p] = edges[p];
                if (prev[p] != edges[p]) is_new = true;
                p = edges[p];
            } while (p != node);
            if (is_new) {
                metrics_record_deadlock();
                logger_log("DEADLOCK", "DEADLOCK DETECTED (circular wait, new cycle)");
                p = node;
                do {
                    logger_log("DEADLOCK", "WFG T%zu -> T%zu (mutex R%zu)",
                               p, edges[p], obs[p].resource_id);
                    p = edges[p];
                } while (p != node);
            }
        }
        node = root;
        while (node < n && color[node] == 1) {
            color[node] = 2;
            node = edges[node];
        }
    }
    for (size_t i = 0; i < n; ++i) prev[i] = current[i];
}

void *deadlock_run(void *arg)
{
    DeadlockContext *ctx = arg;
    if (!ctx || !ctx->stop || !ctx->thread_count || !ctx->resource_count ||
        !ctx->check_interval_ms) return NULL;
    size_t n = ctx->thread_count, nr = ctx->resource_count;
    ThreadObservation *obs = calloc(n, sizeof(*obs));
    size_t *owners = calloc(nr, sizeof(*owners));
    size_t *edges = calloc(n, sizeof(*edges)), *prev = calloc(n, sizeof(*prev));
    size_t *current = calloc(n, sizeof(*current));
    unsigned char *color = calloc(n, sizeof(*color));
    if (!obs || !owners || !edges || !prev || !current || !color) {
        logger_log("DEADLOCK", "ERROR: allocation failed");
        goto cleanup;
    }
    for (size_t i = 0; i < n; ++i) prev[i] = NO_THREAD;
    uint64_t last_status = monotonic_time_ns();
    while (!atomic_load(ctx->stop)) {
        if (monitor_snapshot(obs, owners) != 0) {
            logger_log("DEADLOCK", "ERROR: snapshot failed");
            break;
        }
        inspect(n, nr, obs, owners, edges, prev, current, color);
        uint64_t now = monotonic_time_ns();
        if (now - last_status >= 1000000000ULL) {
            size_t mutex = 0, empty = 0, full = 0;
            for (size_t i = 0; i < n; ++i) {
                if (obs[i].state != THREAD_BLOCKED) continue;
                if (obs[i].reason == WAIT_MUTEX) ++mutex;
                else if (obs[i].reason == WAIT_BUFFER_EMPTY) ++empty;
                else if (obs[i].reason == WAIT_BUFFER_FULL) ++full;
            }
            logger_log("MONITOR", "blocked mutex=%zu buffer_empty=%zu buffer_full=%zu",
                       mutex, empty, full);
            last_status = now;
        }
        unsigned int left = ctx->check_interval_ms;
        while (left && !atomic_load(ctx->stop)) {
            unsigned int chunk = left > 10 ? 10 : left;
            sleep_ms(chunk); left -= chunk;
        }
    }
cleanup:
    free(color); free(current); free(prev); free(edges); free(owners); free(obs);
    return NULL;
}
