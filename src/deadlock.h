#ifndef DEADLOCK_H
#define DEADLOCK_H

#include <stddef.h>
#include <stdatomic.h>
#include "common/types.h"

typedef struct {
    size_t thread_count;
    size_t resource_count;
    unsigned int check_interval_ms;
    const atomic_bool *stop;

    /* Üretici-tüketici bağlantıları (thread_count öğe). Tampon kapasitesinden
     * doğan döngüsel beklemeyi bulmak için gerekir; NULL ise yalnızca
     * mutex çevrimleri aranır. */
    const ThreadConfig *threads;
} DeadlockContext;

/* Kilitlenme kontrolü yapan izleyici thread */
void *deadlock_run(void *arg);

#endif
