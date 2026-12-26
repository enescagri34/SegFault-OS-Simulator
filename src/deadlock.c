#include "deadlock.h"
#include "monitor.h"
#include "metrics.h"
#include "logger.h"
#include "common/utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Kilitlenme izleyicisi
 * ---------------------
 * Düzenli aralıklarla monitor modülünden tutarlı bir kopya (snapshot) alır ve
 * üç durumu arar:
 *   1. Mutex çevrimi    : Wait-for Graph üzerinde kapalı döngü.
 *   2. Kapasite çevrimi : dolu/boş tampon beklemelerinin birbirine bağlı olması
 *                         (ör. A>C1>B, B>C2>A iken iki tamponun da dolması).
 *   3. Kaynak çekişmesi : bir mutex için bekleyen işçiler (kilitlenme olmayabilir).
 * İzleyici tampon mutex'lerini hiç almaz; gözlem, uygulamayı bloke etmez. */

/* Kapasite çevrimi bu süre boyunca hiç değişmezse kilitlenme sayılır. Semaforu
 * verilmiş ama henüz uyanmamış bir işçi böylece yanlış alarm üretmez. */
#define CAPACITY_CONFIRM_NS 500000000ULL
#define STATUS_PERIOD_NS 1000000000ULL
#define NAME_LIST_LENGTH 512

/* Wait-for Graph taramasında düğüm renkleri */
enum { UNVISITED, ON_PATH, DONE };

/* İzleyicinin çalışma alanı; döngü boyunca yeniden kullanılır. */
typedef struct {
    const DeadlockContext *ctx;

    ThreadObservation *obs;   /* Son snapshot: işçi durumları */
    size_t *owners;           /* Son snapshot: mutex sahipleri */

    size_t *edges;            /* WFG: işçi -> beklediği mutex'in sahibi */
    size_t *prev;             /* Önceki turda çevrimde olan kenarlar */
    size_t *current;          /* Bu turda çevrimde olan kenarlar */
    unsigned char *color;

    bool *stuck;              /* Kapasite çevriminde olabilecek işçiler */
    uint64_t *stuck_epoch;    /* Adayların durum sayacı (0: aday değil) */
    uint64_t stuck_since;     /* Aday kümenin değişmeden kaldığı ilk an */
    bool stuck_reported;

    size_t *contention;       /* Mutex başına son bildirilen bekleyen sayısı */
} Detector;

static void detector_free(Detector *d)
{
    free(d->obs);
    free(d->owners);
    free(d->edges);
    free(d->prev);
    free(d->current);
    free(d->color);
    free(d->stuck);
    free(d->stuck_epoch);
    free(d->contention);
}

/* Bellek yetersizse false döner; ayrılanları detector_free temizler. */
static bool detector_init(Detector *d, const DeadlockContext *ctx)
{
    size_t n = ctx->thread_count, nr = ctx->resource_count;
    *d = (Detector){.ctx = ctx};
    d->obs = calloc(n, sizeof(*d->obs));
    d->owners = calloc(nr, sizeof(*d->owners));
    d->edges = calloc(n, sizeof(*d->edges));
    d->prev = calloc(n, sizeof(*d->prev));
    d->current = calloc(n, sizeof(*d->current));
    d->color = calloc(n, sizeof(*d->color));
    d->stuck = calloc(n, sizeof(*d->stuck));
    d->stuck_epoch = calloc(n, sizeof(*d->stuck_epoch));
    d->contention = calloc(nr, sizeof(*d->contention));
    if (!d->obs || !d->owners || !d->edges || !d->prev || !d->current ||
        !d->color || !d->stuck || !d->stuck_epoch || !d->contention)
        return false;
    for (size_t i = 0; i < n; ++i)
        d->prev[i] = NO_THREAD;
    return true;
}

/* Listeye bir işçi adı ekler; yer kalmazsa listeyi sessizce keser. */
static void append_name(char *list, size_t size, size_t thread_id)
{
    char name[MAX_NAME_LENGTH];
    size_t used = strlen(list);
    logger_thread_name(thread_id, name, sizeof(name));
    if (used + strlen(name) + 2 < size)
        snprintf(list + used, size - used, "%s%s", used ? " " : "", name);
}

/* --- 1. Mutex çevrimi ---------------------------------------------------- */

/* Mutex bekleyen her işçiden, mutex'in sahibine bir kenar çizer.
 * Bir işçi aynı anda tek mutex beklediği için en fazla bir çıkış kenarı vardır. */
static void build_wait_for_graph(Detector *d)
{
    size_t n = d->ctx->thread_count, nr = d->ctx->resource_count;
    for (size_t i = 0; i < n; ++i) {
        const ThreadObservation *o = &d->obs[i];
        d->edges[i] = d->current[i] = NO_THREAD;
        d->color[i] = UNVISITED;
        if (o->state == THREAD_BLOCKED && o->reason == WAIT_MUTEX &&
            o->resource_id < nr && d->owners[o->resource_id] < n)
            d->edges[i] = d->owners[o->resource_id];
    }
}

/* Yeni bulunan çevrimi sayar ve kenarlarını loglar. */
static void report_mutex_cycle(Detector *d, size_t start)
{
    metrics_record_deadlock();
    logger_log("DEADLOCK", "DEADLOCK DETECTED (circular wait, new cycle)");
    size_t node = start;
    do {
        char from[MAX_NAME_LENGTH], to[MAX_NAME_LENGTH];
        char resource[LOG_RESOURCE_LENGTH];
        logger_thread_name(node, from, sizeof(from));
        logger_thread_name(d->edges[node], to, sizeof(to));
        logger_resource_name(d->obs[node].resource_id, resource, sizeof(resource));
        logger_log("DEADLOCK", "WFG %s -> %s (mutex %s)", from, to, resource);
        node = d->edges[node];
    } while (node != start);
}

/* Çevrim varsa true döner. Süren bir çevrim yeniden sayılmaz. */
static bool find_mutex_cycles(Detector *d)
{
    size_t n = d->ctx->thread_count;
    bool found = false;
    build_wait_for_graph(d);

    for (size_t root = 0; root < n; ++root) {
        if (d->color[root] != UNVISITED)
            continue;

        /* Kenarları izle; aktif yoldaki düğüme dönülürse çevrim vardır. */
        size_t node = root;
        while (node < n && d->color[node] == UNVISITED) {
            d->color[node] = ON_PATH;
            node = d->edges[node];
        }
        if (node < n && d->color[node] == ON_PATH) {
            bool is_new = false;
            size_t p = node;
            do {
                d->current[p] = d->edges[p];
                if (d->prev[p] != d->edges[p])
                    is_new = true;
                p = d->edges[p];
            } while (p != node);
            found = true;
            if (is_new)
                report_mutex_cycle(d, node);
        }

        /* Bu yol tamamen incelendi. */
        for (node = root; node < n && d->color[node] == ON_PATH; node = d->edges[node])
            d->color[node] = DONE;
    }
    memcpy(d->prev, d->current, n * sizeof(*d->prev));
    return found;
}

/* --- 2. Kapasite çevrimi ------------------------------------------------- */

/* helper ilerleyebilse, bloke waiter'ın beklemesini sona erdirebilir mi?
 * Dolu tamponu ondan tüketenler, boş tamponu ona üretenler, mutex'i sahibi açar. */
static bool can_release(const Detector *d, size_t helper, size_t waiter)
{
    const ThreadObservation *o = &d->obs[waiter];
    const ThreadConfig *t = &d->ctx->threads[helper];
    switch (o->reason) {
    case WAIT_BUFFER_FULL:
        return t->type != THREAD_PRODUCER && t->input_buffer == o->resource_id;
    case WAIT_BUFFER_EMPTY:
        return t->type != THREAD_CONSUMER && t->output_buffer == o->resource_id;
    case WAIT_MUTEX:
        return o->resource_id < d->ctx->resource_count &&
               d->owners[o->resource_id] == helper;
    default:
        return false;
    }
}

/* Çizge indirgeme (graph reduction) ile döngüsel bekleyenleri bulur.
 * Bir tamponu birden çok işçi açabileceği için tek kenarlı WFG yetmez:
 *   a) Çalışan işçilerin açabileceği beklemeler tekrar tekrar elenir.
 *   b) Kendisini açabilecek hiçbir aday kalmayanlar elenir (bunlar döngü değil,
 *      örneğin hiç üreticisi olmayan bir tamponu bekleyen işçidir).
 * Geriye kalan her işçi yalnızca kendisi gibi bloke işçileri beklemektedir. */
static size_t reduce_blocked(Detector *d)
{
    size_t n = d->ctx->thread_count, nr = d->ctx->resource_count, left = 0;
    for (size_t i = 0; i < n; ++i)
        d->stuck[i] = d->obs[i].state == THREAD_BLOCKED;

    bool changed = true;
    while (changed) {                       /* (a) ilerleyebilecekleri ele */
        changed = false;
        for (size_t i = 0; i < n; ++i) {
            if (!d->stuck[i])
                continue;
            /* Sahibi olmayan mutex bir sonraki denemede alınabilir. */
            bool free_mutex = d->obs[i].reason == WAIT_MUTEX &&
                              d->obs[i].resource_id < nr &&
                              d->owners[d->obs[i].resource_id] == NO_THREAD;
            bool released = free_mutex;
            for (size_t j = 0; j < n && !released; ++j)
                released = !d->stuck[j] && d->obs[j].state != THREAD_TERMINATED &&
                           can_release(d, j, i);
            if (released) {
                d->stuck[i] = false;
                changed = true;
            }
        }
    }

    changed = true;
    while (changed) {                       /* (b) döngüde olmayanları ele */
        changed = false;
        for (size_t i = 0; i < n; ++i) {
            bool waits_for_stuck = false;
            for (size_t j = 0; j < n && !waits_for_stuck; ++j)
                waits_for_stuck = d->stuck[j] && can_release(d, j, i);
            if (d->stuck[i] && !waits_for_stuck) {
                d->stuck[i] = false;
                changed = true;
            }
        }
    }

    for (size_t i = 0; i < n; ++i)
        left += d->stuck[i];
    return left;
}

/* Her bloke işçinin neyi ve kimleri beklediğini yazar. */
static void report_capacity_cycle(const Detector *d)
{
    size_t n = d->ctx->thread_count;
    metrics_record_deadlock();
    logger_log("DEADLOCK", "DEADLOCK DETECTED (circular wait on buffer capacity)");
    for (size_t i = 0; i < n; ++i) {
        if (!d->stuck[i])
            continue;
        char name[MAX_NAME_LENGTH], resource[LOG_RESOURCE_LENGTH];
        char helpers[NAME_LIST_LENGTH] = "";
        for (size_t j = 0; j < n; ++j)
            if (d->stuck[j] && can_release(d, j, i))
                append_name(helpers, sizeof(helpers), j);
        logger_thread_name(i, name, sizeof(name));
        logger_resource_name(d->obs[i].resource_id, resource, sizeof(resource));
        logger_log("DEADLOCK", "WFG %s -> {%s} (%s %s)", name, helpers,
                   d->obs[i].reason == WAIT_BUFFER_FULL ? "full buffer" :
                   d->obs[i].reason == WAIT_BUFFER_EMPTY ? "empty buffer" : "mutex",
                   resource);
    }
}

/* Aynı aday kümesi, hiçbir işçinin durumu değişmeden yeterince uzun
 * kalırsa kilitlenme bir kez bildirilir. */
static void find_capacity_cycle(Detector *d, uint64_t now)
{
    size_t left = reduce_blocked(d);
    bool same = true;
    for (size_t i = 0; i < d->ctx->thread_count; ++i) {
        uint64_t epoch = d->stuck[i] ? d->obs[i].epoch : 0;
        if (d->stuck_epoch[i] != epoch)
            same = false;
        d->stuck_epoch[i] = epoch;
    }
    if (left == 0 || !same) {
        d->stuck_since = now;
        d->stuck_reported = false;
    } else if (!d->stuck_reported && now - d->stuck_since >= CAPACITY_CONFIRM_NS) {
        report_capacity_cycle(d);
        d->stuck_reported = true;
    }
}

/* --- 3. Kaynak çekişmesi ve durum özeti ---------------------------------- */

/* Bekleyeni olan her mutex için sahibi ve bekleyenleri yazar. Bekleyen
 * sayısı değişmedikçe satır yinelenmez. */
static void report_contention(Detector *d)
{
    for (size_t r = 0; r < d->ctx->resource_count; ++r) {
        char waiting[NAME_LIST_LENGTH] = "";
        size_t count = 0;
        for (size_t i = 0; i < d->ctx->thread_count; ++i) {
            if (d->obs[i].state == THREAD_BLOCKED &&
                d->obs[i].reason == WAIT_MUTEX && d->obs[i].resource_id == r) {
                append_name(waiting, sizeof(waiting), i);
                ++count;
            }
        }
        if (count > 0 && count != d->contention[r]) {
            char owner[MAX_NAME_LENGTH] = "-", resource[LOG_RESOURCE_LENGTH];
            if (d->owners[r] != NO_THREAD)
                logger_thread_name(d->owners[r], owner, sizeof(owner));
            logger_resource_name(r, resource, sizeof(resource));
            logger_log("MONITOR", "CONTENTION mutex %s owner=%s waiting=%zu (%s)",
                       resource, owner, count, waiting);
        }
        d->contention[r] = count;
    }
}

/* Saniyede bir: bloke işçilerin bekleme nedenine göre dağılımı. */
static void report_status(Detector *d)
{
    size_t mutex = 0, empty = 0, full = 0;
    for (size_t i = 0; i < d->ctx->thread_count; ++i) {
        if (d->obs[i].state != THREAD_BLOCKED)
            continue;
        if (d->obs[i].reason == WAIT_MUTEX)
            ++mutex;
        else if (d->obs[i].reason == WAIT_BUFFER_EMPTY)
            ++empty;
        else if (d->obs[i].reason == WAIT_BUFFER_FULL)
            ++full;
    }
    logger_log("MONITOR", "blocked mutex=%zu buffer_empty=%zu buffer_full=%zu",
               mutex, empty, full);
    report_contention(d);
}

/* --- İzleyici döngüsü ---------------------------------------------------- */

void *deadlock_run(void *arg)
{
    DeadlockContext *ctx = arg;
    if (!ctx || !ctx->stop || !ctx->thread_count || !ctx->resource_count ||
        !ctx->check_interval_ms)
        return NULL;

    Detector d;
    if (!detector_init(&d, ctx)) {
        logger_log("DEADLOCK", "ERROR: allocation failed");
        detector_free(&d);
        return NULL;
    }

    uint64_t last_status = monotonic_time_ns();
    while (!atomic_load(ctx->stop)) {
        if (monitor_snapshot(d.obs, d.owners) != 0) {
            logger_log("DEADLOCK", "ERROR: snapshot failed");
            break;
        }
        uint64_t now = monotonic_time_ns();

        /* Mutex çevrimi varken tampon beklemeleri onun sonucudur; aynı
         * kilitlenmeyi iki kez saymamak için ayrıca aranmaz. */
        bool mutex_cycle = find_mutex_cycles(&d);
        if (!mutex_cycle && ctx->threads != NULL)
            find_capacity_cycle(&d, now);

        if (now - last_status >= STATUS_PERIOD_NS) {
            report_status(&d);
            last_status = now;
        }

        /* Durdurma isteğine hızlı yanıt için bekleme parçalara bölünür. */
        unsigned int left = ctx->check_interval_ms;
        while (left > 0 && !atomic_load(ctx->stop)) {
            unsigned int step = left > 10 ? 10 : left;
            sleep_ms(step);
            left -= step;
        }
    }
    detector_free(&d);
    return NULL;
}
