
#include <stdio.h>
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>

#include "buffer.h"
#include "common/utils.h"

#define TEST_ITEMS 10000

/* Test iş parçacıklarının ortak bilgileri */
typedef struct {
    Buffer *buffer;
    atomic_bool *stop;
    int result;
    bool push;
} TestContext;

/* Dolu veya boş tampon beklemesini test eder. */
static void *waiting_worker(void *arg)
{
    TestContext *ctx = arg;
    int value;

    if (ctx->push) {
        ctx->result = buffer_push(
            ctx->buffer, 99, 1, ctx->stop);
    } else {
        ctx->result = buffer_pop(
            ctx->buffer, &value, 1, ctx->stop);
    }

    return NULL;
}

/* Eşzamanlı çalışma için test üreticisi */
static void *test_producer(void *arg)
{
    TestContext *ctx = arg;

    for (int i = 0; i < TEST_ITEMS; i++) {
        assert(buffer_push(
            ctx->buffer, i, 0, ctx->stop) == 0);
    }

    return NULL;
}

/* Eşzamanlı çalışma için test tüketicisi */
static void *test_consumer(void *arg)
{
    TestContext *ctx = arg;
    int value;

    for (int i = 0; i < TEST_ITEMS; i++) {
        assert(buffer_pop(
            ctx->buffer, &value, 1, ctx->stop) == 0);

        assert(value == i);
    }

    return NULL;
}

int main(void)
{
    atomic_bool stop = ATOMIC_VAR_INIT(false);

    BufferConfig config = {
        .name = "A",
        .capacity = 3
    };

    Buffer *buffer = buffer_create(&config, 0);

    assert(buffer != NULL);
    assert(buffer_count(buffer) == 0);
    assert(buffer_is_empty(buffer) && !buffer_is_full(buffer));

    printf("[PASS] Buffer creation\n");

    /* Veri ekleme testi */
    assert(buffer_push(buffer, 10, 0, &stop) == 0);
    assert(buffer_push(buffer, 20, 0, &stop) == 0);
    assert(buffer_push(buffer, 30, 0, &stop) == 0);
    assert(buffer_count(buffer) == 3);
    assert(!buffer_is_empty(buffer));

    printf("[PASS] Buffer push\n");

    /* FIFO sıralaması testi */
    int value;

    assert(buffer_pop(buffer, &value, 1, &stop) == 0);
    assert(value == 10);

    printf("[PASS] Buffer pop and FIFO\n");

    /* Dairesel indeks testi */
    assert(buffer_push(buffer, 40, 0, &stop) == 0);

    assert(buffer_pop(buffer, &value, 1, &stop) == 0);
    assert(value == 20);

    assert(buffer_pop(buffer, &value, 1, &stop) == 0);
    assert(value == 30);

    assert(buffer_pop(buffer, &value, 1, &stop) == 0);
    assert(value == 40);

    assert(buffer_count(buffer) == 0);

    printf("[PASS] Circular buffer wrap-around\n");

    /* Boş tamponda bekleyen tüketiciyi durdur. */
    pthread_t worker;

    TestContext ctx = {
        .buffer = buffer,
        .stop = &stop,
        .result = 0,
        .push = false
    };

    assert(pthread_create(
        &worker, NULL, waiting_worker, &ctx) == 0);

    sleep_ms(50);
    atomic_store(&stop, true);

    assert(pthread_join(worker, NULL) == 0);
    assert(ctx.result == ECANCELED);

    printf("[PASS] Empty buffer cancellation\n");

    /* Dolu tamponda bekleyen üreticiyi durdur. */
    atomic_store(&stop, false);

    for (int i = 0; i < 3; i++) {
        assert(buffer_push(buffer, i, 0, &stop) == 0);
    }

    ctx.push = true;
    ctx.result = 0;

    assert(pthread_create(
        &worker, NULL, waiting_worker, &ctx) == 0);

    sleep_ms(50);
    atomic_store(&stop, true);

    assert(pthread_join(worker, NULL) == 0);
    assert(ctx.result == ECANCELED);
    assert(buffer_count(buffer) == 3);
    assert(buffer_is_full(buffer) && !buffer_is_empty(buffer));

    printf("[PASS] Full buffer cancellation\n");

    /* Tamponu eşzamanlı çalışma testine hazırla. */
    atomic_store(&stop, false);

    for (int i = 0; i < 3; i++) {
        assert(buffer_pop(
            buffer, &value, 1, &stop) == 0);
        assert(value == i);
    }

    /* Gerçek üretici-tüketici eşzamanlılık testi */
    pthread_t producer;
    pthread_t consumer;

    assert(pthread_create(
        &producer, NULL, test_producer, &ctx) == 0);

    assert(pthread_create(
        &consumer, NULL, test_consumer, &ctx) == 0);

    assert(pthread_join(producer, NULL) == 0);
    assert(pthread_join(consumer, NULL) == 0);

    assert(buffer_count(buffer) == 0);

    printf("[PASS] Concurrent producer-consumer\n");
    printf("[PASS] %d items transferred correctly\n",
           TEST_ITEMS);

    buffer_destroy(buffer);

    printf("\nALL BUFFER TESTS PASSED!\n");

    return 0;
}
