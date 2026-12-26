#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config.h"
#include "monitor.h"
#include "metrics.h"
#include "logger.h"
#include "deadlock.h"
#include "consumer.h"
#include "producer.h"
#include "common/utils.h"

static void config_case(const char *path, const char *text, bool valid)
{
    FILE *f = fopen(path, "w");
    assert(f);
    assert(fputs(text, f) >= 0);
    assert(!fclose(f));
    SimulationConfig cfg = {0};
    int rc = config_load(path, &cfg);
    if (valid) {
        assert(!rc && !config_validate(&cfg));
        assert(cfg.thread_count >= 3);
    } else {
        assert(rc != 0);
        assert(cfg.buffers == NULL && cfg.threads == NULL);
    }
    config_free(&cfg);
}

static void test_config(const char *path)
{
    SimulationConfig cfg = {0};
    assert(!config_load("configs/experiment5.txt", &cfg));
    assert(cfg.duration_seconds == 60 && cfg.buffer_count == 2 &&
           cfg.thread_count == 12);
    size_t p = 0, ab = 0, ba = 0, c = 0;
    for (size_t i = 0; i < cfg.thread_count; ++i) {
        const ThreadConfig *t = &cfg.threads[i];
        if (t->type == THREAD_PRODUCER) {
            assert(t->output_buffer == 0 && t->interval_ms == 100); ++p;
        } else {
            assert(t->interval_ms == 10);
            if (t->type == THREAD_CONSUMER) { assert(t->input_buffer == 0); ++c; }
            else if (t->input_buffer == 0 && t->output_buffer == 1) ++ab;
            else if (t->input_buffer == 1 && t->output_buffer == 0) ++ba;
        }
    }
    assert(p == 2 && ab == 2 && ba == 6 && c == 2);
    config_free(&cfg);
    config_case(path, "C2:10\n P1 > A # comment\n A > C1 > B\n B > C2\n"
                      "t : 2\n A [ 5 ]\n B[4] // comment\nP1:3\nC1:1\n", true);
    /* Windows: UTF-8 BOM ve CRLF satır sonları; yönergedeki yorum biçimi. */
    config_case(path, "\xEF\xBB\xBF" "A[22] //paylaşılan A\r\nt:20 //süre\r\n\r\n"
                      "P1>A\r\nA>C1\r\nA>C2\r\nP1:2\r\nC1:2\r\nC2:3\r\n", true);
    const char *bad[] = {
        "A[5]\nt:1\nP1>A\nA>C1\nA>C2\nP1:1\nC1:1\n",
        "A[5]\nA[5]\nt:1\n",
        "A[5]\nt:1\nP1>Z\nA>C1\nA>C2\nP1:1\nC1:1\nC2:1\n",
        "A[0]\nt:1\n",
        "A[5]\nt:1\nP1>A\nP1>A\n",
        "A[5]\nt:1\nA>C1>B>D\n",
        "A[5]\nP1>A\nA>C1\nA>C2\nP1:1\nC1:1\nC2:1\n",
        "A[999999999999999999999999]\n",
        "A[5]\nt:1\nP1>A\nA>C1\nA>C2\nP1:0\nC1:1\nC2:1\n",
        "A[5]\nt:1\nP1>A\nA>C1\nP1:1\nC1:1\n",
        "A[5]\nt:1\nP1:1\nP1:2\n",
        "A[5]\nt:-1\n"
    };
    for (size_t i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i)
        config_case(path, bad[i], false);
    puts("[PASS] Parser: ordered/unordered declarations, exact experiment 5 topology, 12 invalid cases");
}

static void test_monitor(void)
{
    assert(monitor_init(3, 2) == 0);
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    ThreadObservation threads[3];
    size_t owners[2];
    assert(monitor_try_acquire(&m, 0, 0) == 0);
    assert(monitor_try_acquire(&m, 1, 0) == EBUSY);
    assert(monitor_snapshot(threads, owners) == 0);
    assert(owners[0] == 0 && owners[1] == NO_THREAD);
    assert(threads[1].state == THREAD_BLOCKED && threads[1].reason == WAIT_MUTEX);
    assert(monitor_release(&m, 1, 0) == EPERM);
    assert(monitor_release(&m, 0, 0) == 0);
    assert(monitor_try_acquire(&m, 1, 0) == 0);
    assert(monitor_snapshot(threads, owners) == 0 && owners[0] == 1);
    assert(threads[1].reason == WAIT_NONE && threads[1].state == THREAD_RUNNING);
    assert(monitor_release(&m, 1, 0) == 0);
    assert(pthread_mutex_destroy(&m) == 0);
    monitor_destroy();
    puts("[PASS] Monitor actual mutex ownership, contention, wrong-owner release and snapshot");
}

static void *log_worker(void *arg)
{
    size_t id = *(size_t *)arg;
    char name[16];
    snprintf(name, sizeof(name), "T%zu", id);
    for (int i = 0; i < 100; ++i) logger_log(name, "ITEM %d", i);
    return NULL;
}

static void test_logger(const char *path)
{
    assert(!logger_init(path));
    pthread_t threads[4];
    size_t ids[] = {0, 1, 2, 3};
    for (size_t i = 0; i < 4; ++i)
        assert(!pthread_create(&threads[i], NULL, log_worker, &ids[i]));
    for (size_t i = 0; i < 4; ++i) assert(!pthread_join(threads[i], NULL));
    logger_close();
    FILE *f = fopen(path, "r");
    assert(f);
    bool seen[4][100] = {{false}};
    char line[256];
    size_t count = 0;
    while (fgets(line, sizeof(line), f)) {
        size_t id; int item;
        assert(sscanf(line, "[%*[^]]] T%zu ITEM %d", &id, &item) == 2);
        assert(id < 4 && item >= 0 && item < 100 && !seen[id][item]);
        seen[id][item] = true;
        ++count;
    }
    assert(count == 400);
    fclose(f);
    puts("[PASS] Logger: 400 complete and unique concurrent lines");
}

static void test_detector(const char *logpath, const char *metricpath)
{
    assert(!monitor_init(2, 2));
    assert(!logger_init(logpath));
    assert(!metrics_init(2));
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    DeadlockContext detector = {.thread_count=2, .resource_count=2,
                               .check_interval_ms=10, .stop=&stop};
    pthread_t watcher;
    assert(!pthread_create(&watcher, NULL, deadlock_run, &detector));
    /* Kapasite beklemeleri kaynak sahipliğinden bağımsızdır. */
    monitor_set_state(0, THREAD_BLOCKED, WAIT_BUFFER_EMPTY, 0);
    monitor_set_state(1, THREAD_BLOCKED, WAIT_BUFFER_FULL, 1);
    sleep_ms(60);

    BufferConfig bc[] = {{"A", 3}, {"B", 3}};
    Buffer *buffers[] = {buffer_create(&bc[0], 0), buffer_create(&bc[1], 1)};
    assert(buffers[0] && buffers[1]);
    atomic_uint ready = ATOMIC_VAR_INIT(0);
    ThreadConfig tc[] = {{"C1", THREAD_TRANSFORMER, 0, 1, 10},
                         {"C2", THREAD_TRANSFORMER, 1, 0, 10}};
    WorkerContext workers[2];
    pthread_t threads[2];
    for (size_t i = 0; i < 2; ++i) {
        workers[i] = (WorkerContext){.thread_id=i, .config=&tc[i],
            .buffers=buffers, .buffer_count=2, .stop=&stop, .deadlock_ready=&ready};
        assert(!pthread_create(&threads[i], NULL, consumer_run, &workers[i]));
    }
    uint64_t start = monotonic_time_ns();
    while (atomic_load(&ready) != 2 && monotonic_time_ns() - start < 1000000000ULL)
        sleep_ms(1);
    assert(atomic_load(&ready) == 2);
    sleep_ms(250); /* Çok sayıda snapshot, aynı çevrim bir kez sayılmalı. */
    atomic_store(&stop, true);
    for (size_t i = 0; i < 2; ++i) {
        assert(!pthread_join(threads[i], NULL));
        assert(!workers[i].result);
    }
    assert(!pthread_join(watcher, NULL));

    /* Gerçek metriğin sayısını terminal özeti üzerinden kontrol et. */
    fflush(stdout);
    int saved = dup(STDOUT_FILENO);
    assert(saved >= 0);
    FILE *mf = fopen(metricpath, "w");
    assert(mf && dup2(fileno(mf), STDOUT_FILENO) >= 0);
    metrics_print_summary(1.0);
    fflush(stdout);
    assert(dup2(saved, STDOUT_FILENO) >= 0);
    close(saved); fclose(mf);
    FILE *f = fopen(metricpath, "r");
    assert(f);
    char line[1024]; bool found = false;
    while (fgets(line, sizeof(line), f))
        if (strstr(line, "METRICS ") && strstr(line, " deadlocks=1 ")) found = true;
    fclose(f);
    assert(found);

    logger_close();
    f = fopen(logpath, "r");
    assert(f);
    size_t detected = 0, edges = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "DEADLOCK DETECTED")) detected++;
        if (strstr(line, "WFG T")) edges++;
    }
    fclose(f);
    assert(detected == 1 && edges == 2);
    buffer_destroy(buffers[0]); buffer_destroy(buffers[1]);
    monitor_destroy(); metrics_destroy();
    puts("[PASS] Real deadlock detector: repeated snapshots count one actual cycle; safe cleanup");
}

/* İki aktarıcı ve üretici iki küçük tamponu doldurur; hiçbiri mutex
 * tutmadığı hâlde kimse ilerleyemez. Tam olarak bir kilitlenme sayılmalı.
 * final_consumer varken aynı döngü ilerler; kilitlenme bildirilmemelidir.
 * Ayrıca günlük sırası denetlenir: mutex'in tek sahibi vardır ve hiçbir öğe
 * eklenmeden önce tüketilmiş görünmez. */
static void test_capacity(const char *logpath, bool final_consumer)
{
    BufferConfig bc[] = {{"A", 2}, {"B", 2}};
    ThreadConfig tc[] = {{"P1", THREAD_PRODUCER, NO_BUFFER, 0, 2},
                         {"C1", THREAD_TRANSFORMER, 0, 1, 2},
                         {"C2", THREAD_TRANSFORMER, 1, 0, 2},
                         {"C3", THREAD_CONSUMER, 0, NO_BUFFER, 2}};
    size_t n = final_consumer ? 4 : 3;
    SimulationConfig cfg = {1, 2, n, bc, tc};
    Buffer *buffers[] = {buffer_create(&bc[0], 0), buffer_create(&bc[1], 1)};
    assert(buffers[0] && buffers[1]);
    assert(!monitor_init(n, 2) && !logger_init(logpath) && !metrics_init(n));
    logger_set_names(&cfg);

    atomic_bool stop = ATOMIC_VAR_INIT(false);
    DeadlockContext detector = {.thread_count=n, .resource_count=2,
        .check_interval_ms=10, .stop=&stop, .threads=tc};
    WorkerContext workers[4];
    pthread_t threads[4], watcher;
    assert(!pthread_create(&watcher, NULL, deadlock_run, &detector));
    for (size_t i = 0; i < n; ++i) {
        workers[i] = (WorkerContext){.thread_id=i, .config=&tc[i],
            .buffers=buffers, .buffer_count=2, .stop=&stop};
        assert(!pthread_create(&threads[i], NULL,
                               i == 0 ? producer_run : consumer_run, &workers[i]));
    }
    sleep_ms(1800);
    atomic_store(&stop, true);
    for (size_t i = 0; i < n; ++i)
        assert(!pthread_join(threads[i], NULL) && !workers[i].result);
    assert(!pthread_join(watcher, NULL));
    if (!final_consumer)
        assert(buffer_is_full(buffers[0]) && buffer_is_full(buffers[1]));
    logger_close();

    FILE *f = fopen(logpath, "r");
    assert(f);
    char line[1024], owner[2][32] = {"", ""};
    size_t detected = 0, edges = 0, acquired = 0;
    long items[2] = {0, 0};
    while (fgets(line, sizeof(line), f)) {
        char name[32], action[32], buffer = 0;
        unsigned int r;
        if (strstr(line, "DEADLOCK DETECTED")) detected++;
        if (strstr(line, "WFG ")) edges++;
        if (sscanf(line, "[%*[^]]] %31s MUTEX R%u(%*[^)]) %31s", name, &r, action) == 3) {
            assert(r < 2);
            if (!strcmp(action, "acquired")) {
                assert(owner[r][0] == '\0');
                strcpy(owner[r], name);
                acquired++;
            } else {
                assert(!strcmp(action, "released") && !strcmp(owner[r], name));
                owner[r][0] = '\0';
            }
        } else if (sscanf(line, "[%*[^]]] %31s %31s %*d %*s buffer %c",
                          name, action, &buffer) == 3) {
            r = buffer == 'B';
            assert(!strcmp(owner[r], name));   /* Olay kritik bölgenin içinde */
            items[r] += strcmp(action, "CONSUMED") ? 1 : -1;
            assert(items[r] >= 0 && items[r] <= 2);
        }
    }
    fclose(f);
    assert(acquired > 0);
    assert(detected == (final_consumer ? 0u : 1u));
    assert(edges == (final_consumer ? 0u : 3u));
    buffer_destroy(buffers[0]);
    buffer_destroy(buffers[1]);
    monitor_destroy();
    metrics_destroy();
    puts(final_consumer
         ? "[PASS] Circular data flow with a final consumer: no false deadlock"
         : "[PASS] Full-buffer circular wait: detected exactly once; log order is consistent");
}

int main(void)
{
    char path[] = "/tmp/segfault-config-XXXXXX", log[] = "/tmp/segfault-log-XXXXXX";
    char metric[] = "/tmp/segfault-metrics-XXXXXX";
    int fd = mkstemp(path); assert(fd >= 0); close(fd);
    fd = mkstemp(log); assert(fd >= 0); close(fd);
    fd = mkstemp(metric); assert(fd >= 0); close(fd);
    test_config(path);
    test_monitor();
    test_logger(log);
    test_detector(log, metric);
    test_capacity(log, false);
    test_capacity(log, true);
    unlink(path); unlink(log); unlink(metric);
    puts("ALL TEAM MODULE TESTS PASSED!");
}
