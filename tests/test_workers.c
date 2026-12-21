#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <pthread.h>
#include <stdatomic.h>

#include "buffer.h"
#include "producer.h"
#include "consumer.h"
#include "common/utils.h"

#define PRODUCERS 4
#define CONSUMERS 4
#define PER_PRODUCER 3000
#define TOTAL (PRODUCERS * PER_PRODUCER)

typedef struct {
    Buffer *buffer;
    atomic_bool *stop;
    size_t id;
    atomic_uint *seen;
} StressContext;

/* Her üretici farklı bir aralık üretir; kayıp/tekrar ölçülebilir. */
static void *stress_producer(void *arg)
{
    StressContext *ctx = arg;
    for (int i = 0; i < PER_PRODUCER; ++i) {
        int value = (int)ctx->id * PER_PRODUCER + i;
        assert(buffer_push(ctx->buffer, value, ctx->id, ctx->stop) == 0);
    }
    return NULL;
}

static void *stress_consumer(void *arg)
{
    StressContext *ctx = arg;
    for (int i = 0; i < TOTAL / CONSUMERS; ++i) {
        int value = -1;
        assert(buffer_pop(ctx->buffer, &value, ctx->id, ctx->stop) == 0);
        assert(value >= 0 && value < TOTAL);
        assert(atomic_fetch_add(&ctx->seen[value], 1) == 0);
    }
    return NULL;
}

static void test_mpmc(void)
{
    BufferConfig cfg = {"A", 5};
    Buffer *b = buffer_create(&cfg, 0);
    assert(b != NULL);
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    static atomic_uint seen[TOTAL];
    for (int i = 0; i < TOTAL; ++i)
        atomic_init(&seen[i], 0);
    pthread_t threads[PRODUCERS + CONSUMERS];
    StressContext contexts[PRODUCERS + CONSUMERS];
    for (size_t i = 0; i < PRODUCERS + CONSUMERS; ++i) {
        contexts[i] = (StressContext){b, &stop, i, seen};
        assert(pthread_create(&threads[i], NULL,
               i < PRODUCERS ? stress_producer : stress_consumer,
               &contexts[i]) == 0);
    }
    for (size_t i = 0; i < PRODUCERS + CONSUMERS; ++i)
        assert(pthread_join(threads[i], NULL) == 0);
    for (int i = 0; i < TOTAL; ++i)
        assert(atomic_load(&seen[i]) == 1);
    assert(buffer_count(b) == 0);
    buffer_destroy(b);
    printf("[PASS] MPMC: %d unique items, no loss or duplicates\n", TOTAL);
}

static void test_pipeline(void)
{
    BufferConfig a = {"A", 4}, b = {"B", 4};
    Buffer *buffers[] = {buffer_create(&a, 0), buffer_create(&b, 1)};
    assert(buffers[0] != NULL && buffers[1] != NULL);
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    ThreadConfig configs[] = {
        {"P1", THREAD_PRODUCER, NO_BUFFER, 0, 2},
        {"C1", THREAD_TRANSFORMER, 0, 1, 2},
        {"C2", THREAD_CONSUMER, 1, NO_BUFFER, 2}
    };
    WorkerContext ctx[3];
    pthread_t threads[3];
    for (size_t i = 0; i < 3; ++i) {
        ctx[i] = (WorkerContext){.thread_id=i, .config=&configs[i],
                     .buffers=buffers, .buffer_count=2, .stop=&stop};
        assert(pthread_create(&threads[i], NULL,
               i == 0 ? producer_run : consumer_run, &ctx[i]) == 0);
    }
    sleep_ms(300);
    atomic_store(&stop, true);
    for (size_t i = 0; i < 3; ++i) {
        assert(pthread_join(threads[i], NULL) == 0);
        assert(ctx[i].result == 0);
    }
    assert(ctx[0].produced > 0 && ctx[1].transferred > 0 && ctx[2].consumed > 0);
    uint64_t pending = ctx[1].consumed - ctx[1].transferred;
    assert(pending <= 1);
    assert(ctx[0].produced == ctx[2].consumed + pending +
           buffer_count(buffers[0]) + buffer_count(buffers[1]));
    buffer_destroy(buffers[0]);
    buffer_destroy(buffers[1]);
    puts("[PASS] Producer -> A -> transformer -> B -> consumer; item conservation");
}

static void test_long_delay(void)
{
    BufferConfig cfg = {"A", 2};
    Buffer *buffers[] = {buffer_create(&cfg, 0)};
    assert(buffers[0] != NULL);
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    ThreadConfig config = {"P1", THREAD_PRODUCER, NO_BUFFER, 0, 60000};
    WorkerContext ctx = {.thread_id=0, .config=&config, .buffers=buffers,
                         .buffer_count=1, .stop=&stop};
    pthread_t worker;
    assert(pthread_create(&worker, NULL, producer_run, &ctx) == 0);
    sleep_ms(30);
    uint64_t start = monotonic_time_ns();
    atomic_store(&stop, true);
    assert(pthread_join(worker, NULL) == 0);
    assert(monotonic_time_ns() - start < 1000000000ULL);
    assert(ctx.result == 0 && ctx.produced == 0);
    buffer_destroy(buffers[0]);
    puts("[PASS] Long interval cancellation does not wait 60 seconds");
}

static void test_deadlock_cancellation(void)
{
    BufferConfig a = {"A", 5}, b = {"B", 5};
    Buffer *buffers[] = {buffer_create(&a, 0), buffer_create(&b, 1)};
    assert(buffers[0] != NULL && buffers[1] != NULL);
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    atomic_uint ready = ATOMIC_VAR_INIT(0);
    ThreadConfig configs[] = {
        {"C1", THREAD_TRANSFORMER, 0, 1, 10},
        {"C2", THREAD_TRANSFORMER, 1, 0, 10}
    };
    WorkerContext ctx[2];
    pthread_t threads[2];
    for (size_t i = 0; i < 2; ++i) {
        ctx[i] = (WorkerContext){.thread_id=i, .config=&configs[i],
                      .buffers=buffers, .buffer_count=2, .stop=&stop,
                      .deadlock_ready=&ready};
        assert(pthread_create(&threads[i], NULL, consumer_run, &ctx[i]) == 0);
    }
    uint64_t start = monotonic_time_ns();
    while (atomic_load(&ready) != 2 &&
           monotonic_time_ns() - start < 1000000000ULL)
        sleep_ms(1);
    assert(atomic_load(&ready) == 2);
    /* İki gerçek kilit tutulur, ikinci kilitler için beklenir. */
    sleep_ms(30);
    atomic_store(&stop, true);
    for (size_t i = 0; i < 2; ++i) {
        assert(pthread_join(threads[i], NULL) == 0);
        assert(ctx[i].result == 0);
    }
    /* Kilitler gerçekten bırakıldı mı? */
    atomic_store(&stop, false);
    assert(buffer_push(buffers[0], 42, 0, &stop) == 0);
    assert(buffer_push(buffers[1], 43, 1, &stop) == 0);
    int value;
    assert(buffer_pop(buffers[0], &value, 0, &stop) == 0 && value == 42);
    assert(buffer_pop(buffers[1], &value, 1, &stop) == 0 && value == 43);
    buffer_destroy(buffers[0]);
    buffer_destroy(buffers[1]);
    puts("[PASS] Opposite mutex acquisition: cancellation releases both locks");
}

static void test_invalid_worker(void)
{
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    ThreadConfig invalid = {"P1", THREAD_PRODUCER, NO_BUFFER, 9, 10};
    Buffer *buffers[] = {NULL};
    WorkerContext ctx = {.thread_id=0, .config=&invalid, .buffers=buffers,
                         .buffer_count=1, .stop=&stop};
    producer_run(&ctx);
    assert(ctx.result == EINVAL && atomic_load(&stop));
    puts("[PASS] Invalid worker configuration safely stops simulation");
}

static void test_invalid_buffer(void)
{
    BufferConfig zero = {"A", 0};
    BufferConfig huge = {"B", SIZE_MAX};
    assert(buffer_create(NULL, 0) == NULL);
    assert(buffer_create(&zero, 0) == NULL);
    assert(buffer_create(&huge, 0) == NULL);
    puts("[PASS] Invalid buffer capacities rejected");
}

int main(void)
{
    test_invalid_buffer();
    test_mpmc();
    test_pipeline();
    test_long_delay();
    test_deadlock_cancellation();
    test_invalid_worker();
    puts("ALL WORKER TESTS PASSED!");
    return 0;
}
