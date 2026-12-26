#include "config.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <inttypes.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Yapılandırma ayrıştırıcısı
 * --------------------------
 * Desteklenen satırlar (sıra önemli değildir):
 *   A[22]    tampon ve kapasitesi        t:20    çalışma süresi (sn)
 *   P1>A     üretici -> tampon           P1:2    işçi aralığı (ms)
 *   A>C1     tampon -> tüketici
 *   B>C3>A   tampon -> aktarıcı -> tampon
 * "//" veya "#" ile başlayan yorumlar ve boş satırlar atlanır. */

/* Bağlantısı ve süresi ayrı satırlarda gelebilen, henüz tamamlanmamış işçi.
 * Tampon adları, bütün dosya okunduktan sonra indekse çevrilir. */
typedef struct {
    char name[MAX_NAME_LENGTH], input[MAX_NAME_LENGTH], output[MAX_NAME_LENGTH];
    ThreadType type;
    unsigned int interval;
    bool linked, timed;
} PendingThread;

/* Baştaki ve sondaki boşlukları (Windows satır sonu \r dahil) siler. */
static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        ++s;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        --end;
    *end = '\0';
    return s;
}

/* Ad harfle başlamalı; harf, rakam ve alt çizgi içerebilir. */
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
        if (!isdigit((unsigned char)*s))
            return false;
    return true;
}

/* 1..maximum aralığında bir tamsayı okur; işaret, taşma ve artık karakteri reddeder. */
static int positive_number(const char *s, uintmax_t maximum, uintmax_t *out)
{
    if (!isdigit((unsigned char)*s))
        return EINVAL;
    errno = 0;
    char *end;
    uintmax_t n = strtoumax(s, &end, 10);
    if (errno == ERANGE || n > maximum || n == 0 || *end)
        return EINVAL;
    *out = n;
    return 0;
}

/* Adı verilen tamponun indeksini, yoksa NO_BUFFER döndürür. */
static size_t buffer_index(const SimulationConfig *cfg, const char *name)
{
    for (size_t i = 0; i < cfg->buffer_count; ++i)
        if (!strcmp(cfg->buffers[i].name, name))
            return i;
    return NO_BUFFER;
}

/* İşçiyi listede bulur; ilk kez görülüyorsa listeye ekler. */
static int pending_get(PendingThread **list, size_t *count, const char *name,
                       PendingThread **out)
{
    for (size_t i = 0; i < *count; ++i) {
        if (!strcmp((*list)[i].name, name)) {
            *out = &(*list)[i];
            return 0;
        }
    }
    if (*count >= SIZE_MAX / sizeof(**list))
        return EOVERFLOW;
    PendingThread *p = realloc(*list, (*count + 1) * sizeof(*p));
    if (!p)
        return ENOMEM;
    *list = p;
    *out = &p[(*count)++];
    **out = (PendingThread){0};
    strcpy((*out)->name, name);
    return 0;
}

/* "A[22]": yeni tampon tanımı. open, '[' karakterini gösterir. */
static int parse_buffer(char *line, char *open, SimulationConfig *cfg)
{
    char *close = strchr(open + 1, ']');
    if (!close || *trim(close + 1))
        return EINVAL;
    *open = *close = '\0';
    char *name = trim(line);
    uintmax_t cap;
    /* Tampon adı, süre anahtarı (t) veya işçi kimlikleriyle karışmamalı. */
    if (!valid_name(name) || !strcmp(name, "t") ||
        worker_name(name, 'P') || worker_name(name, 'C') ||
        buffer_index(cfg, name) != NO_BUFFER ||
        positive_number(trim(open + 1), SEM_VALUE_MAX, &cap))
        return EINVAL;
    if (cfg->buffer_count >= SIZE_MAX / sizeof(*cfg->buffers))
        return EOVERFLOW;
    BufferConfig *p = realloc(cfg->buffers, (cfg->buffer_count + 1) * sizeof(*p));
    if (!p)
        return ENOMEM;
    cfg->buffers = p;
    BufferConfig *b = &p[cfg->buffer_count++];
    *b = (BufferConfig){0};
    strcpy(b->name, name);
    b->capacity = (size_t)cap;
    return 0;
}

/* "t:20" çalışma süresi (sn) veya "P1:2" işçi aralığı (ms). */
static int parse_timing(char *line, char *colon, SimulationConfig *cfg,
                        PendingThread **pending, size_t *pending_count)
{
    *colon = '\0';
    char *name = trim(line);
    uintmax_t n;
    if (positive_number(trim(colon + 1), UINT_MAX, &n))
        return EINVAL;
    if (!strcmp(name, "t")) {
        if (cfg->duration_seconds)
            return EINVAL;                  /* Süre iki kez verilmiş */
        cfg->duration_seconds = (unsigned int)n;
        return 0;
    }
    if (!worker_name(name, 'P') && !worker_name(name, 'C'))
        return EINVAL;
    PendingThread *p;
    int rc = pending_get(pending, pending_count, name, &p);
    if (rc)
        return rc;
    if (p->timed)
        return EINVAL;                      /* Aynı işçiye ikinci aralık */
    p->timed = true;
    p->interval = (unsigned int)n;
    return 0;
}

/* "P1>A", "A>C1" veya "B>C3>A": işçi türünü ve bağlantılarını belirler. */
static int parse_link(char *line, char *arrow,
                      PendingThread **pending, size_t *pending_count)
{
    *arrow = '\0';
    char *a = trim(line), *b = arrow + 1, *c = NULL;
    char *second = strchr(b, '>');
    if (second) {
        *second = '\0';
        c = trim(second + 1);
        if (strchr(c, '>') || !valid_name(c))
            return EINVAL;
    }
    b = trim(b);
    if (!valid_name(a) || !valid_name(b))
        return EINVAL;

    const char *name, *input = "", *output = "";
    ThreadType type;
    if (worker_name(a, 'P') && !c) {
        type = THREAD_PRODUCER;
        name = a;
        output = b;
    } else if (worker_name(b, 'C')) {
        /* Üçüncü ad varsa tüketici aynı zamanda üretir (aktarıcı). */
        type = c ? THREAD_TRANSFORMER : THREAD_CONSUMER;
        name = b;
        input = a;
        output = c ? c : "";
    } else {
        return EINVAL;
    }

    PendingThread *p;
    int rc = pending_get(pending, pending_count, name, &p);
    if (rc)
        return rc;
    if (p->linked)
        return EINVAL;                      /* Aynı işçiye ikinci bağlantı */
    p->linked = true;
    p->type = type;
    strcpy(p->input, input);
    strcpy(p->output, output);
    return 0;
}

/* Satırın türünü ayırt edici karakterinden bulur ve ilgili işleve iletir. */
static int parse_line(char *line, SimulationConfig *cfg,
                      PendingThread **pending, size_t *pending_count)
{
    char *open = strchr(line, '[');
    char *colon = strchr(line, ':');
    char *arrow = strchr(line, '>');
    if (open && !colon && !arrow)
        return parse_buffer(line, open, cfg);
    if (colon && !open && !arrow)
        return parse_timing(line, colon, cfg, pending, pending_count);
    if (arrow && !open && !colon)
        return parse_link(line, arrow, pending, pending_count);
    return EINVAL;
}

/* Başarısız yüklemeden sonra veya ikinci kez çağrılması da güvenlidir. */
void config_free(SimulationConfig *cfg)
{
    if (!cfg)
        return;
    free(cfg->buffers);
    free(cfg->threads);
    *cfg = (SimulationConfig){0};
}

/* Yapının bütününü denetler: en az 3 iş parçacığı, en az bir üretici ve bir
 * tüketici, benzersiz adlar, geçerli kapasite, aralık ve tampon indeksleri. */
int config_validate(const SimulationConfig *cfg)
{
    if (!cfg || !cfg->duration_seconds || !cfg->buffer_count ||
        cfg->thread_count < 3 || !cfg->buffers || !cfg->threads)
        return EINVAL;

    for (size_t i = 0; i < cfg->buffer_count; ++i) {
        const BufferConfig *b = &cfg->buffers[i];
        if (!memchr(b->name, '\0', MAX_NAME_LENGTH) || !valid_name(b->name) ||
            !b->capacity || b->capacity > SEM_VALUE_MAX ||
            b->capacity > SIZE_MAX / sizeof(int))
            return EINVAL;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(cfg->buffers[j].name, b->name))
                return EINVAL;
    }

    bool producer = false, consumer = false;
    for (size_t i = 0; i < cfg->thread_count; ++i) {
        const ThreadConfig *t = &cfg->threads[i];
        if (!memchr(t->name, '\0', MAX_NAME_LENGTH) || !t->interval_ms)
            return EINVAL;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(cfg->threads[j].name, t->name))
                return EINVAL;

        bool input_ok = t->input_buffer < cfg->buffer_count;
        bool output_ok = t->output_buffer < cfg->buffer_count;
        switch (t->type) {
        case THREAD_PRODUCER:               /* Yalnızca çıkışı olur */
            if (!worker_name(t->name, 'P') ||
                t->input_buffer != NO_BUFFER || !output_ok)
                return EINVAL;
            producer = true;
            break;
        case THREAD_CONSUMER:               /* Yalnızca girişi olur */
            if (!worker_name(t->name, 'C') ||
                !input_ok || t->output_buffer != NO_BUFFER)
                return EINVAL;
            consumer = true;
            break;
        case THREAD_TRANSFORMER:            /* Girişi ve çıkışı olur */
            if (!worker_name(t->name, 'C') || !input_ok || !output_ok)
                return EINVAL;
            consumer = true;
            break;
        default:
            return EINVAL;
        }
    }
    return producer && consumer ? 0 : EINVAL;
}

/* Bekleyen işçiyi kesin yapıya çevirir; eksik bilgi varsa nedenini yazar. */
static int resolve_thread(const char *path, const PendingThread *p,
                          const SimulationConfig *cfg, ThreadConfig *t)
{
    if (!p->linked || !p->timed) {
        fprintf(stderr, "%s: %s has no %s\n", path, p->name,
                p->linked ? "interval (e.g. P1:10)" : "buffer link (e.g. P1>A)");
        return EINVAL;
    }
    strcpy(t->name, p->name);
    t->type = p->type;
    t->interval_ms = p->interval;
    t->input_buffer = *p->input ? buffer_index(cfg, p->input) : NO_BUFFER;
    t->output_buffer = *p->output ? buffer_index(cfg, p->output) : NO_BUFFER;

    const char *missing = NULL;
    if (*p->input && t->input_buffer == NO_BUFFER)
        missing = p->input;
    else if (*p->output && t->output_buffer == NO_BUFFER)
        missing = p->output;
    if (missing) {
        fprintf(stderr, "%s: %s uses undefined buffer %s\n", path, p->name, missing);
        return EINVAL;
    }
    return 0;
}

/* Dosyayı satır satır okur, bağlantıları çözer ve sonucu doğrular.
 * Hata durumunda cfg boşaltılır ve errno türünde bir kod döndürülür. */
int config_load(const char *path, SimulationConfig *cfg)
{
    if (!cfg)
        return EINVAL;
    *cfg = (SimulationConfig){0};
    if (!path)
        return EINVAL;
    FILE *f = fopen(path, "r");
    if (!f) {
        int open_rc = errno;
        fprintf(stderr, "%s: cannot open configuration (%s)\n",
                path, strerror(open_rc));
        return open_rc;
    }

    PendingThread *pending = NULL;
    size_t count = 0, line_no = 0, capacity = 0;
    char *line = NULL;
    int rc = 0;
    while (getline(&line, &capacity, f) != -1) {
        ++line_no;
        char *text = line;
        /* Windows editörlerinin eklediği UTF-8 BOM işaretini atla. */
        if (line_no == 1 && strncmp(text, "\xEF\xBB\xBF", 3) == 0)
            text += 3;

        /* Önce gelen yorum işaretinden sonrasını at. */
        char *comment = strstr(text, "//"), *hash = strchr(text, '#');
        if (hash && (!comment || hash < comment))
            comment = hash;
        if (comment)
            *comment = '\0';
        char *s = trim(text);
        if (!*s)
            continue;
        rc = parse_line(s, cfg, &pending, &count);
        if (rc) {
            fprintf(stderr, "%s:%zu: invalid configuration (%s)\n",
                    path, line_no, strerror(rc));
            break;
        }
    }
    if (!rc && !feof(f))
        rc = errno ? errno : EIO;           /* Okuma yarıda kaldı */
    free(line);
    fclose(f);

    if (!rc && count > 0) {
        cfg->threads = calloc(count, sizeof(*cfg->threads));
        if (!cfg->threads)
            rc = ENOMEM;
        else
            cfg->thread_count = count;
    }
    for (size_t i = 0; !rc && i < count; ++i)
        rc = resolve_thread(path, &pending[i], cfg, &cfg->threads[i]);
    free(pending);

    if (!rc)
        rc = config_validate(cfg);
    if (rc) {
        fprintf(stderr, "%s: configuration rejected (%s)\n", path, strerror(rc));
        config_free(cfg);
    }
    return rc;
}
