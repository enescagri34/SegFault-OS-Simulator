#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "producer.h"
#include "consumer.h"
#include "core_events.h"
#ifdef SEGFAULT_INTEGRATED
#include "config.h"
#include "deadlock.h"
#endif

/* Sinyal işleyicisi yalnızca güvenli bayrağı değiştirir. */
static volatile sig_atomic_t interrupted;
static void interrupt_handler(int signum)
{
    (void)signum;
    interrupted = 1;
}

/* Ayrıştırıcıdan gelen indekslerin çalışma öncesinde kontrolü. */
static int validate_runtime(const SimulationConfig *cfg)
{
    if (cfg == NULL || cfg->duration_seconds == 0 ||
        cfg->buffer_count == 0 || cfg->thread_count < 3 ||
        cfg->buffers == NULL || cfg->threads == NULL)
        return EINVAL;

    for (size_t i = 0; i < cfg->thread_count; ++i) {
        const ThreadConfig *t = &cfg->threads[i];
        if (t->interval_ms == 0 ||
            (t->type != THREAD_PRODUCER &&
             t->type != THREAD_CONSUMER &&
             t->type != THREAD_TRANSFORMER) ||
            (t->type != THREAD_PRODUCER && t->input_buffer >= cfg->buffer_count) ||
            (t->type != THREAD_CONSUMER && t->output_buffer >= cfg->buffer_count))
            return EINVAL;
    }
    return 0;
}

/* Özel deney için ters yönlü, farklı tamponlara bağlı iki aktarıcı seç. */
static bool find_deadlock_pair(const SimulationConfig *cfg, size_t *a, size_t *b)
{
    for (size_t i = 0; i < cfg->thread_count; ++i) {
        const ThreadConfig *x = &cfg->threads[i];
        if (x->type != THREAD_TRANSFORMER || x->input_buffer == x->output_buffer)
            continue;
        for (size_t j = i + 1; j < cfg->thread_count; ++j) {
            const ThreadConfig *y = &cfg->threads[j];
            if (y->type == THREAD_TRANSFORMER &&
                x->input_buffer == y->output_buffer &&
                x->output_buffer == y->input_buffer) {
                *a = i;
                *b = j;
                return true;
            }
        }
    }
    return false;
}

static int run_simulation(const SimulationConfig *cfg, bool deliberate_deadlock,
                          const char *log_path)
{
    int rc = validate_runtime(cfg);
    if (rc != 0)
        return rc;

    size_t probe_a = NO_THREAD, probe_b = NO_THREAD;
    if (deliberate_deadlock && !find_deadlock_pair(cfg, &probe_a, &probe_b)) {
        fprintf(stderr, "--deadlock requires two opposite transformers (A>C1>B and B>C2>A).\n");
        return EINVAL;
    }

    Buffer **buffers = calloc(cfg->buffer_count, sizeof(*buffers));
    WorkerContext *contexts = calloc(cfg->thread_count, sizeof(*contexts));
    pthread_t *workers = calloc(cfg->thread_count, sizeof(*workers));
    size_t created = 0;
    atomic_bool stop = ATOMIC_VAR_INIT(false);
    atomic_uint ready = ATOMIC_VAR_INIT(0);
#ifdef SEGFAULT_INTEGRATED
    bool logger_ready = false, metrics_ready = false;
    bool monitor_ready = false, detector_started = false;
    pthread_t detector;
    DeadlockContext detector_ctx = {
        .thread_count = cfg->thread_count,
        .resource_count = cfg->buffer_count,
        .check_interval_ms = 20,
        .stop = &stop,
        .threads = cfg->threads
    };
#else
    (void)log_path;
#endif
    if (buffers == NULL || contexts == NULL || workers == NULL) {
        rc = ENOMEM;
        goto cleanup;
    }

    for (size_t i = 0; i < cfg->buffer_count; ++i) {
        buffers[i] = buffer_create(&cfg->buffers[i], i);
        if (buffers[i] == NULL) {
            fprintf(stderr, "Buffer initialization failed: %s\n", cfg->buffers[i].name);
            rc = EINVAL;
            goto cleanup;
        }
    }
#ifdef SEGFAULT_INTEGRATED
    if ((rc = logger_init(log_path)) != 0) {
        fprintf(stderr, "Cannot open log file '%s': %s\n", log_path, strerror(rc));
        goto cleanup;
    }
    logger_ready = true;
    logger_set_names(cfg);
    if ((rc = metrics_init(cfg->thread_count)) != 0)
        goto cleanup;
    metrics_ready = true;
    if ((rc = monitor_init(cfg->thread_count, cfg->buffer_count)) != 0)
        goto cleanup;
    monitor_ready = true;
    for (size_t i = 0; i < cfg->thread_count; ++i)
        monitor_set_state(i, THREAD_CREATED, WAIT_NONE, NO_BUFFER);
#endif

    printf("Starting %zu workers, %zu buffers, %u s%s\n",
           cfg->thread_count, cfg->buffer_count, cfg->duration_seconds,
           deliberate_deadlock ? " (deliberate deadlock)" : "");

    /* Süre, işçilerin oluşturulmasından itibaren ölçülür. */
    uint64_t start = monotonic_time_ns();
    if (start == 0) {
        rc = EIO;
        goto cleanup;
    }
#ifdef SEGFAULT_INTEGRATED
    rc = pthread_create(&detector, NULL, deadlock_run, &detector_ctx);
    if (rc != 0)
        goto cleanup;
    detector_started = true;
#endif
    for (size_t i = 0; i < cfg->thread_count; ++i) {
        contexts[i] = (WorkerContext){
            .thread_id = i,
            .config = &cfg->threads[i],
            .buffers = buffers,
            .buffer_count = cfg->buffer_count,
            .stop = &stop,
            .deadlock_ready = i == probe_a || i == probe_b ? &ready : NULL
        };
        void *(*entry)(void *) = cfg->threads[i].type == THREAD_PRODUCER
                                 ? producer_run : consumer_run;
        rc = pthread_create(&workers[i], NULL, entry, &contexts[i]);
        if (rc != 0)
            break;
        created++;
    }

    const uint64_t duration_ns = (uint64_t)cfg->duration_seconds * 1000000000ULL;
    while (rc == 0 && !interrupted && !atomic_load(&stop) &&
           monotonic_time_ns() - start < duration_ns)
        sleep_ms(10);

    /* Önce durdur, sonra işçileri birleştir ve en son kaynakları yok et. */
    atomic_store(&stop, true);
    uint64_t end = monotonic_time_ns();
    for (size_t i = 0; i < created; ++i) {
        int join_rc = pthread_join(workers[i], NULL);
        if (join_rc != 0) {
            /* Hâlâ çalışan işçinin belleğini serbest bırakma. */
            fprintf(stderr, "pthread_join failed: %s\n", strerror(join_rc));
            exit(EXIT_FAILURE);
        }
        if (rc == 0 && contexts[i].result != 0)
            rc = contexts[i].result;
    }
#ifdef SEGFAULT_INTEGRATED
    if (detector_started) {
        int join_rc = pthread_join(detector, NULL);
        if (join_rc != 0) {
            fprintf(stderr, "Detector join failed: %s\n", strerror(join_rc));
            exit(EXIT_FAILURE);
        }
    }
    metrics_print_summary((double)(end - start) / 1000000000.0);
#endif

    uint64_t produced = 0, final = 0, transferred = 0, in_flight = 0;
    size_t remaining = 0;
    for (size_t i = 0; i < created; ++i) {
        produced += contexts[i].produced;
        if (cfg->threads[i].type == THREAD_CONSUMER)
            final += contexts[i].consumed;
        if (cfg->threads[i].type == THREAD_TRANSFORMER) {
            transferred += contexts[i].transferred;
            in_flight += contexts[i].consumed - contexts[i].transferred;
        }
    }
    for (size_t i = 0; i < cfg->buffer_count; ++i) {
        size_t items = buffer_count(buffers[i]);
        remaining += items;
        printf("BUFFER %s: %zu/%zu%s\n", cfg->buffers[i].name, items,
               cfg->buffers[i].capacity,
               buffer_is_full(buffers[i]) ? " (full)" :
               buffer_is_empty(buffers[i]) ? " (empty)" : "");
    }
    printf("Elapsed: %.3f s | Produced: %" PRIu64 " | Final consumed: %" PRIu64
           " | Transferred: %" PRIu64 " | Remaining: %zu | In flight at stop: %" PRIu64 "\n",
           (double)(end - start) / 1000000000.0,
           produced, final, transferred, remaining, in_flight);

    /* Harici üretilen veri ya tüketildi, ya tamponda, ya da aktarıcıdaydı. */
    if (rc == 0 && produced != final + remaining + in_flight) {
        fprintf(stderr, "Item conservation check failed.\n");
        rc = EIO;
    }
    if (rc == 0)
        puts("Simulation stopped cleanly.");

cleanup:
#ifdef SEGFAULT_INTEGRATED
    if (monitor_ready)
        monitor_destroy();
    if (metrics_ready)
        metrics_destroy();
    if (logger_ready)
        logger_close();
#endif
    if (buffers != NULL)
        for (size_t i = 0; i < cfg->buffer_count; ++i)
            buffer_destroy(buffers[i]);
    free(workers);
    free(contexts);
    free(buffers);
    return rc;
}

int main(int argc, char **argv)
{
    struct sigaction action = {0};
    action.sa_handler = interrupt_handler;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) != 0 ||
        sigaction(SIGTERM, &action, NULL) != 0) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    int rc;
#ifdef SEGFAULT_INTEGRATED
    if (argc < 2 || argc > 4) {
        fprintf(stderr, "Usage: %s CONFIG [--deadlock] [LOG_FILE]\n", argv[0]);
        return EXIT_FAILURE;
    }
    bool deliberate_deadlock = false;
    const char *log_path = "logs/simulation.log";
    bool log_overridden = false;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--deadlock") == 0 && !deliberate_deadlock)
            deliberate_deadlock = true;
        else if (argv[i][0] != '-' && !log_overridden) {
            log_path = argv[i];
            log_overridden = true;
        } else {
            fprintf(stderr, "Invalid argument: %s\n", argv[i]);
            return EXIT_FAILURE;
        }
    }
    SimulationConfig cfg = {0};
    rc = config_load(argv[1], &cfg);
    if (rc == 0)
        rc = config_validate(&cfg);
    if (rc == 0)
        rc = run_simulation(&cfg, deliberate_deadlock, log_path);
    config_free(&cfg);
#else
    /* Açıkça etiketlenmiş bağımsız demo; gerçek deney değildir. */
    if (argc != 1) {
        fprintf(stderr, "Core-only demo: run without arguments. Use make MODE=full after integrating team modules.\n");
        return EXIT_FAILURE;
    }
    (void)argv;
    BufferConfig buffers[] = {{"A", 6}, {"B", 6}};
    ThreadConfig threads[] = {
        {"P1", THREAD_PRODUCER, NO_BUFFER, 0, 10},
        {"P2", THREAD_PRODUCER, NO_BUFFER, 0, 10},
        {"C1", THREAD_TRANSFORMER, 0, 1, 10},
        {"C2", THREAD_CONSUMER, 1, NO_BUFFER, 10}
    };
    SimulationConfig cfg = {2, 2, 4, buffers, threads};
    puts("CORE DEMO (monitoring, configuration and metrics modules not linked)");
    rc = run_simulation(&cfg, false, NULL);
#endif
    if (rc != 0)
        fprintf(stderr, "Simulation failed: %s (code %d).\n", strerror(rc), rc);
    return rc == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
