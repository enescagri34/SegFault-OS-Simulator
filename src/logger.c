#include "logger.h"
#include "common/utils.h"
#include <errno.h>
#include <stdbool.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Dosya ve terminal çıktısını eşzamanlı yazımlara karşı koruyan kilit. */
static pthread_mutex_t log_guard = PTHREAD_MUTEX_INITIALIZER;
static FILE *stream;                  /* Olay günlüğü dosyası */
static uint64_t start_ns;             /* Zaman damgalarının başlangıcı */
static bool verbose;                  /* Tüm olaylar terminale de yazılsın mı? */
static const SimulationConfig *names; /* Kimlik -> ad eşlemesi (salt okunur) */

/* Günlük dosyasını açar ve zaman başlangıcını kaydeder. */
int logger_init(const char *path)
{
    if (!path)
        return EINVAL;

    pthread_mutex_lock(&log_guard);
    if (stream) {
        /* Aynı anda yalnızca bir günlük açık olabilir. */
        pthread_mutex_unlock(&log_guard);
        return EBUSY;
    }
    stream = fopen(path, "w");
    if (!stream) {
        int rc = errno;
        pthread_mutex_unlock(&log_guard);
        return rc;
    }
    start_ns = monotonic_time_ns();
    const char *v = getenv("SEGFAULT_VERBOSE");
    verbose = v && strcmp(v, "1") == 0;
    pthread_mutex_unlock(&log_guard);
    return 0;
}

void logger_set_names(const SimulationConfig *cfg)
{
    names = cfg;
}

void logger_thread_name(size_t id, char *out, size_t size)
{
    if (names && id < names->thread_count)
        snprintf(out, size, "%s", names->threads[id].name);
    else
        snprintf(out, size, "T%zu", id);
}

void logger_resource_name(size_t id, char *out, size_t size)
{
    if (names && id < names->buffer_count)
        snprintf(out, size, "R%zu(%s)", id, names->buffers[id].name);
    else
        snprintf(out, size, "R%zu", id);
}

/* Tek olay satırı bir bütün olarak yazılır; zaman damgası monotoniktir.
 * Yoğun deneylerde terminal özet/deadlock satırlarını, dosya tüm olayları alır. */
void logger_log(const char *name, const char *format, ...)
{
    if (!name || !format)
        return;

    pthread_mutex_lock(&log_guard);
    /* Zaman kilit altında okunur; böylece satırlar zaman sırasındadır. */
    uint64_t now = monotonic_time_ns();
    uint64_t ms = now >= start_ns ? (now - start_ns) / 1000000 : 0;
    va_list args;
    va_start(args, format);
    if (stream) {
        /* Argüman listesi iki kez kullanılabileceği için kopyalanır. */
        va_list copy;
        va_copy(copy, args);
        fprintf(stream, "[%6" PRIu64 ".%03" PRIu64 "] %s ", ms/1000, ms%1000, name);
        vfprintf(stream, format, copy);
        fputc('\n', stream);
        va_end(copy);
    }
    if (verbose || !strcmp(name, "DEADLOCK") || !strcmp(name, "MONITOR")) {
        fprintf(stdout, "[%6" PRIu64 ".%03" PRIu64 "] %s ", ms/1000, ms%1000, name);
        vfprintf(stdout, format, args);
        fputc('\n', stdout);
        fflush(stdout);
    }
    va_end(args);
    pthread_mutex_unlock(&log_guard);
}

/* Günlüğü kapatır; disk dolması gibi yazma hatalarını kullanıcıya bildirir. */
void logger_close(void)
{
    pthread_mutex_lock(&log_guard);
    if (stream) {
        int failed = ferror(stream);
        if (fclose(stream) != 0 || failed)
            fprintf(stderr, "Log write failed.\n");
        stream = NULL;
    }
    names = NULL;
    pthread_mutex_unlock(&log_guard);
}
