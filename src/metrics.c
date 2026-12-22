#include "metrics.h"
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    uint64_t produced, consumed, final, waits, wait_ns;
} Counters;

static pthread_mutex_t guard = PTHREAD_MUTEX_INITIALIZER;
static Counters *counters;
static size_t count;
static uint64_t deadlocks;

int metrics_init(size_t n)
{
    if (!n) return EINVAL;
    pthread_mutex_lock(&guard);
    if (counters) { pthread_mutex_unlock(&guard); return EBUSY; }
    counters = calloc(n, sizeof(*counters));
    if (!counters) { pthread_mutex_unlock(&guard); return ENOMEM; }
    count = n; deadlocks = 0;
    pthread_mutex_unlock(&guard);
    return 0;
}

void metrics_destroy(void)
{
    pthread_mutex_lock(&guard);
    free(counters); counters = NULL; count = 0; deadlocks = 0;
    pthread_mutex_unlock(&guard);
}

void metrics_record_production(size_t id)
{
    pthread_mutex_lock(&guard);
    if (id < count) ++counters[id].produced;
    pthread_mutex_unlock(&guard);
}

void metrics_record_consumption(size_t id, bool final)
{
    pthread_mutex_lock(&guard);
    if (id < count) {
        ++counters[id].consumed;
        if (final) ++counters[id].final;
    }
    pthread_mutex_unlock(&guard);
}

void metrics_record_wait(size_t id, uint64_t ns)
{
    pthread_mutex_lock(&guard);
    if (id < count) {
        ++counters[id].waits;
        counters[id].wait_ns += ns;
    }
    pthread_mutex_unlock(&guard);
}

void metrics_record_deadlock(void)
{
    pthread_mutex_lock(&guard);
    ++deadlocks;
    pthread_mutex_unlock(&guard);
}

void metrics_print_summary(double elapsed)
{
    pthread_mutex_lock(&guard);
    Counters total = {0};
    puts("PERFORMANCE SUMMARY");
    for (size_t i = 0; i < count; ++i) {
        Counters c = counters[i];
        total.produced += c.produced; total.consumed += c.consumed;
        total.final += c.final; total.waits += c.waits; total.wait_ns += c.wait_ns;
        printf("THREAD id=%zu produced=%" PRIu64 " consumed=%" PRIu64
               " final=%" PRIu64 " wait_events=%" PRIu64 " blocked_ms=%.3f\n",
               i, c.produced, c.consumed, c.final, c.waits, c.wait_ns/1e6);
    }
    /* Nihai tüketim sistemin çıktı verimi; aktarma pop'ları ayrıca sayılır. */
    printf("METRICS elapsed_s=%.3f produced=%" PRIu64 " consumed=%" PRIu64
           " final=%" PRIu64 " throughput_items_s=%.3f processing_items_s=%.3f"
           " wait_events=%" PRIu64 " average_wait_ms=%.3f blocked_s=%.6f"
           " deadlocks=%" PRIu64 " deadlocks_per_min=%.3f\n",
           elapsed, total.produced, total.consumed, total.final,
           elapsed > 0 ? total.final / elapsed : 0,
           elapsed > 0 ? total.consumed / elapsed : 0,
           total.waits, total.waits ? (double)total.wait_ns/total.waits/1e6 : 0,
           total.wait_ns/1e9, deadlocks, elapsed > 0 ? deadlocks*60.0/elapsed : 0);
    pthread_mutex_unlock(&guard);
}
