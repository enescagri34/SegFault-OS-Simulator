/* Sadece test için gözlemci/ölçüm taklidi.
 * Takımın gerçek monitor, metrics, logger ve deadlock modülleri değildir. */
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "buffer.h"
#include "producer.h"
#include "consumer.h"
#include "monitor.h"
#include "metrics.h"
#include "logger.h"
#include "common/utils.h"

static pthread_mutex_t fixture_lock = PTHREAD_MUTEX_INITIALIZER;
static size_t owners[2];
static ThreadObservation observations[3];
static atomic_uint production, final_consumption, transfers, waits, log_events;

void monitor_set_state(size_t id, ThreadState state, WaitReason reason, size_t resource)
{
    assert(id < 3);
    pthread_mutex_lock(&fixture_lock);
    observations[id] = (ThreadObservation){
        .state = state, .reason = reason, .resource_id = resource};
    pthread_mutex_unlock(&fixture_lock);
}

int monitor_try_acquire(pthread_mutex_t *mutex, size_t id, size_t resource)
{
    assert(resource < 2 && id < 3);
    pthread_mutex_lock(&fixture_lock);
    int rc = pthread_mutex_trylock(mutex);
    if (rc == 0) {
        assert(owners[resource] == NO_THREAD);
        owners[resource] = id;
        observations[id] = (ThreadObservation){
            .state = THREAD_RUNNING, .reason = WAIT_NONE, .resource_id = NO_BUFFER};
    }
    pthread_mutex_unlock(&fixture_lock);
    return rc;
}

int monitor_release(pthread_mutex_t *mutex, size_t id, size_t resource)
{
    pthread_mutex_lock(&fixture_lock);
    assert(owners[resource] == id);
    int rc = pthread_mutex_unlock(mutex);
    if (rc == 0)
        owners[resource] = NO_THREAD;
    pthread_mutex_unlock(&fixture_lock);
    return rc;
}

void metrics_record_production(size_t id)
{
    assert(id < 3);
    atomic_fetch_add(&production, 1);
}
void metrics_record_consumption(size_t id, bool final)
{
    assert(id < 3);
    atomic_fetch_add(final ? &final_consumption : &transfers, 1);
}
void metrics_record_wait(size_t id, uint64_t duration)
{
    assert(id < 3 && duration > 0);
    atomic_fetch_add(&waits, 1);
}
void logger_thread_name(size_t id, char *out, size_t size)
{
    snprintf(out, size, "T%zu", id);
}
void logger_resource_name(size_t id, char *out, size_t size)
{
    snprintf(out, size, "R%zu", id);
}
void logger_log(const char *name, const char *format, ...)
{
    assert(name != NULL && format != NULL);
    atomic_fetch_add(&log_events, 1);
}

static void test_events(Buffer **buffers)
{
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    ThreadConfig configs[] = {
        {"P1", THREAD_PRODUCER, NO_BUFFER, 0, 1},
        {"C1", THREAD_TRANSFORMER, 0, 1, 2},
        {"C2", THREAD_CONSUMER, 1, NO_BUFFER, 3}
    };
    WorkerContext ctx[3];
    pthread_t workers[3];
    for (size_t i = 0; i < 3; ++i) {
        ctx[i] = (WorkerContext){.thread_id=i, .config=&configs[i],
                      .buffers=buffers, .buffer_count=2, .stop=&stop};
        assert(pthread_create(&workers[i], NULL,
                              i == 0 ? producer_run : consumer_run, &ctx[i]) == 0);
    }
    sleep_ms(200);
    atomic_store(&stop, true);
    for (size_t i = 0; i < 3; ++i) {
        assert(pthread_join(workers[i], NULL) == 0);
        assert(ctx[i].result == 0);
        assert(observations[i].state == THREAD_TERMINATED);
    }
    assert(atomic_load(&production) == ctx[0].produced && ctx[0].produced > 0);
    assert(atomic_load(&transfers) == ctx[1].consumed && ctx[1].consumed > 0);
    assert(atomic_load(&final_consumption) == ctx[2].consumed && ctx[2].consumed > 0);
    assert(atomic_load(&log_events) > 0 && atomic_load(&waits) > 0);
    puts("[PASS] Full-mode core calls monitoring, metrics and logging interfaces");
}

static void test_cycle(Buffer **buffers)
{
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    atomic_uint ready = ATOMIC_VAR_INIT(0);
    ThreadConfig configs[] = {
        {"C1", THREAD_TRANSFORMER, 0, 1, 1},
        {"C2", THREAD_TRANSFORMER, 1, 0, 1}
    };
    WorkerContext ctx[2];
    pthread_t workers[2];
    for (size_t i = 0; i < 2; ++i) {
        ctx[i] = (WorkerContext){.thread_id=i, .config=&configs[i],
                      .buffers=buffers, .buffer_count=2, .stop=&stop,
                      .deadlock_ready=&ready};
        assert(pthread_create(&workers[i], NULL, consumer_run, &ctx[i]) == 0);
    }

    /* Bir test gözlemi: işçi 0, işçi 1'in kilidini bekliyor ve tersi. */
    bool cycle = false;
    uint64_t start = monotonic_time_ns();
    while (!cycle && monotonic_time_ns() - start < 1000000000ULL) {
        pthread_mutex_lock(&fixture_lock);
        cycle = owners[0] == 0 && owners[1] == 1 &&
                observations[0].reason == WAIT_MUTEX &&
                observations[0].resource_id == 1 &&
                observations[1].reason == WAIT_MUTEX &&
                observations[1].resource_id == 0;
        pthread_mutex_unlock(&fixture_lock);
        if (!cycle)
            sleep_ms(1);
    }
    atomic_store(&stop, true);
    for (size_t i = 0; i < 2; ++i) {
        assert(pthread_join(workers[i], NULL) == 0);
        assert(ctx[i].result == 0);
    }
    assert(cycle);
    assert(owners[0] == NO_THREAD && owners[1] == NO_THREAD);
    puts("[PASS] Real circular wait visible through monitor interface; clean shutdown");
}

int main(void)
{
    owners[0] = owners[1] = NO_THREAD;
    BufferConfig a = {"A", 3}, b = {"B", 3};
    Buffer *buffers[] = {buffer_create(&a, 0), buffer_create(&b, 1)};
    assert(buffers[0] != NULL && buffers[1] != NULL);
    test_events(buffers);
    test_cycle(buffers);
    buffer_destroy(buffers[0]);
    buffer_destroy(buffers[1]);
    pthread_mutex_destroy(&fixture_lock);
    puts("ALL CORE HOOK TESTS PASSED (test doubles only)");
}
