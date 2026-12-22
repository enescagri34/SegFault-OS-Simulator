#include "config.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <inttypes.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char name[MAX_NAME_LENGTH], input[MAX_NAME_LENGTH], output[MAX_NAME_LENGTH];
    ThreadType type;
    unsigned int interval;
    bool linked, timed;
} PendingThread;

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) ++s;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) --end;
    *end = '\0';
    return s;
}

static bool valid_name(const char *s)
{
    if (!isalpha((unsigned char)*s) || strlen(s) >= MAX_NAME_LENGTH)
        return false;
    for (; *s; ++s)
        if (!isalnum((unsigned char)*s) && *s != '_')
            return false;
    return true;
}

/* Üretici/tüketici kimlikleri P/C ile başlayıp rakamlardan oluşur. */
static bool worker_name(const char *s, char prefix)
{
    if (!valid_name(s) || s[0] != prefix || s[1] == '\0')
        return false;
    for (++s; *s; ++s)
        if (!isdigit((unsigned char)*s)) return false;
    return true;
}

static int positive_number(const char *s, uintmax_t maximum, uintmax_t *out)
{
    if (!isdigit((unsigned char)*s)) return EINVAL;
    errno = 0;
    char *end;
    uintmax_t n = strtoumax(s, &end, 10);
    if (errno == ERANGE || n > maximum || n == 0 || *end)
        return EINVAL;
    *out = n;
    return 0;
}

static size_t buffer_index(const SimulationConfig *cfg, const char *name)
{
    for (size_t i = 0; i < cfg->buffer_count; ++i)
        if (!strcmp(cfg->buffers[i].name, name)) return i;
    return NO_BUFFER;
}

static int pending_get(PendingThread **list, size_t *count, const char *name,
                       PendingThread **out)
{
    for (size_t i = 0; i < *count; ++i) {
        if (!strcmp((*list)[i].name, name)) {
            *out = &(*list)[i];
            return 0;
        }
    }
    if (*count >= SIZE_MAX / sizeof(**list)) return EOVERFLOW;
    PendingThread *p = realloc(*list, (*count + 1) * sizeof(*p));
    if (!p) return ENOMEM;
    *list = p;
    *out = &p[(*count)++];
    **out = (PendingThread){0};
    strcpy((*out)->name, name);
    return 0;
}

static int parse_line(char *line, SimulationConfig *cfg,
                      PendingThread **pending, size_t *pending_count)
{
    char *open = strchr(line, '[');
    char *colon = strchr(line, ':');
    char *arrow = strchr(line, '>');
    if (open && !colon && !arrow) {
        char *close = strchr(open + 1, ']');
        if (!close || *trim(close + 1)) return EINVAL;
        *open = *close = '\0';
        char *name = trim(line);
        uintmax_t cap;
        if (!valid_name(name) || !strcmp(name, "t") ||
            worker_name(name, 'P') || worker_name(name, 'C') ||
            buffer_index(cfg, name) != NO_BUFFER ||
            positive_number(trim(open + 1), SEM_VALUE_MAX, &cap))
            return EINVAL;
        if (cfg->buffer_count >= SIZE_MAX / sizeof(*cfg->buffers)) return EOVERFLOW;
        BufferConfig *p = realloc(cfg->buffers, (cfg->buffer_count + 1) * sizeof(*p));
        if (!p) return ENOMEM;
        cfg->buffers = p;
        BufferConfig *b = &p[cfg->buffer_count++];
        *b = (BufferConfig){0};
        strcpy(b->name, name);
        b->capacity = (size_t)cap;
        return 0;
    }
    if (colon && !open && !arrow) {
        *colon = '\0';
        char *name = trim(line);
        uintmax_t n;
        if (positive_number(trim(colon + 1), UINT_MAX, &n)) return EINVAL;
        if (!strcmp(name, "t")) {
            if (cfg->duration_seconds) return EINVAL;
            cfg->duration_seconds = (unsigned int)n;
            return 0;
        }
        if (!worker_name(name, 'P') && !worker_name(name, 'C')) return EINVAL;
        PendingThread *p;
        int rc = pending_get(pending, pending_count, name, &p);
        if (rc) return rc;
        if (p->timed) return EINVAL;
        p->timed = true;
        p->interval = (unsigned int)n;
        return 0;
    }
    if (arrow && !open && !colon) {
        *arrow = '\0';
        char *a = trim(line), *b = arrow + 1, *c = NULL;
        char *second = strchr(b, '>');
        if (second) {
            *second = '\0';
            c = trim(second + 1);
            if (strchr(c, '>') || !valid_name(c)) return EINVAL;
        }
        b = trim(b);
        if (!valid_name(a) || !valid_name(b)) return EINVAL;
        const char *name, *input = "", *output = "";
        ThreadType type;
        if (worker_name(a, 'P') && !c) {
            type = THREAD_PRODUCER; name = a; output = b;
        } else if (worker_name(b, 'C')) {
            type = c ? THREAD_TRANSFORMER : THREAD_CONSUMER;
            name = b; input = a; output = c ? c : "";
        } else return EINVAL;
        PendingThread *p;
        int rc = pending_get(pending, pending_count, name, &p);
        if (rc) return rc;
        if (p->linked) return EINVAL;
        p->linked = true; p->type = type;
        strcpy(p->input, input); strcpy(p->output, output);
        return 0;
    }
    return EINVAL;
}

void config_free(SimulationConfig *cfg)
{
    if (!cfg) return;
    free(cfg->buffers);
    free(cfg->threads);
    *cfg = (SimulationConfig){0};
}

int config_validate(const SimulationConfig *cfg)
{
    if (!cfg || !cfg->duration_seconds || !cfg->buffer_count ||
        cfg->thread_count < 3 || !cfg->buffers || !cfg->threads) return EINVAL;
    bool producer = false, consumer = false;
    for (size_t i = 0; i < cfg->buffer_count; ++i) {
        const BufferConfig *b = &cfg->buffers[i];
        if (!memchr(b->name, '\0', MAX_NAME_LENGTH) || !valid_name(b->name) ||
            !b->capacity || b->capacity > SEM_VALUE_MAX ||
            b->capacity > SIZE_MAX / sizeof(int)) return EINVAL;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(cfg->buffers[j].name, b->name)) return EINVAL;
    }
    for (size_t i = 0; i < cfg->thread_count; ++i) {
        const ThreadConfig *t = &cfg->threads[i];
        if (!memchr(t->name, '\0', MAX_NAME_LENGTH) || !t->interval_ms)
            return EINVAL;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(cfg->threads[j].name, t->name)) return EINVAL;
        if (t->type == THREAD_PRODUCER) {
            if (!worker_name(t->name, 'P') || t->input_buffer != NO_BUFFER ||
                t->output_buffer >= cfg->buffer_count) return EINVAL;
            producer = true;
        } else if (t->type == THREAD_CONSUMER || t->type == THREAD_TRANSFORMER) {
            if (!worker_name(t->name, 'C') || t->input_buffer >= cfg->buffer_count ||
                (t->type == THREAD_CONSUMER ? t->output_buffer != NO_BUFFER :
                                             t->output_buffer >= cfg->buffer_count))
                return EINVAL;
            consumer = true;
        } else return EINVAL;
    }
    return producer && consumer ? 0 : EINVAL;
}

int config_load(const char *path, SimulationConfig *cfg)
{
    if (!cfg) return EINVAL;
    *cfg = (SimulationConfig){0};
    if (!path) return EINVAL;
    FILE *f = fopen(path, "r");
    if (!f) return errno;
    PendingThread *pending = NULL;
    size_t count = 0, line_no = 0, capacity = 0;
    char *line = NULL;
    int rc = 0;
    while (getline(&line, &capacity, f) != -1) {
        ++line_no;
        char *comment = strstr(line, "//"), *hash = strchr(line, '#');
        if (hash && (!comment || hash < comment)) comment = hash;
        if (comment) *comment = '\0';
        char *s = trim(line);
        if (!*s) continue;
        rc = parse_line(s, cfg, &pending, &count);
        if (rc) {
            fprintf(stderr, "%s:%zu: invalid configuration (%s)\n",
                    path, line_no, strerror(rc));
            break;
        }
    }
    if (!rc && !feof(f)) rc = errno ? errno : EIO;
    free(line);
    fclose(f);
    if (!rc && count > 0) {
        cfg->threads = calloc(count, sizeof(*cfg->threads));
        if (!cfg->threads) rc = ENOMEM;
        else cfg->thread_count = count;
    }
    for (size_t i = 0; !rc && i < count; ++i) {
        PendingThread *p = &pending[i];
        if (!p->linked || !p->timed) { rc = EINVAL; break; }
        ThreadConfig *t = &cfg->threads[i];
        strcpy(t->name, p->name);
        t->type = p->type;
        t->interval_ms = p->interval;
        t->input_buffer = *p->input ? buffer_index(cfg, p->input) : NO_BUFFER;
        t->output_buffer = *p->output ? buffer_index(cfg, p->output) : NO_BUFFER;
    }
    free(pending);
    if (!rc) rc = config_validate(cfg);
    if (rc) {
        fprintf(stderr, "%s: configuration rejected (%s)\n", path, strerror(rc));
        config_free(cfg);
    }
    return rc;
}
