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

static pthread_mutex_t log_guard = PTHREAD_MUTEX_INITIALIZER;
static FILE *stream;
static uint64_t start_ns;
static bool verbose;

int logger_init(const char *path)
{
    if (!path) return EINVAL;
    pthread_mutex_lock(&log_guard);
    if (stream) { pthread_mutex_unlock(&log_guard); return EBUSY; }
    stream = fopen(path, "w");
    if (!stream) {
        int rc = errno; pthread_mutex_unlock(&log_guard); return rc;
    }
    start_ns = monotonic_time_ns();
    const char *v = getenv("SEGFAULT_VERBOSE");
    verbose = v && strcmp(v, "1") == 0;
    pthread_mutex_unlock(&log_guard);
    return 0;
}

/* Tek olay satırı bir bütün olarak yazılır; zaman damgası monotoniktir.
 * Yoğun deneylerde terminal özet/deadlock satırlarını, dosya tüm olayları alır. */
void logger_log(const char *name, const char *format, ...)
{
    if (!name || !format) return;
    pthread_mutex_lock(&log_guard);
    uint64_t now = monotonic_time_ns();
    uint64_t ms = now >= start_ns ? (now - start_ns) / 1000000 : 0;
    va_list args;
    va_start(args, format);
    if (stream) {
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

void logger_close(void)
{
    pthread_mutex_lock(&log_guard);
    if (stream) {
        int failed = ferror(stream);
        if (fclose(stream) != 0 || failed) fprintf(stderr, "Log write failed.\n");
        stream = NULL;
    }
    pthread_mutex_unlock(&log_guard);
}
