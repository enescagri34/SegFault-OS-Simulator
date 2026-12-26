#ifndef CORE_EVENTS_H
#define CORE_EVENTS_H

#include "monitor.h"
#include "metrics.h"
#include "logger.h"
#include "common/utils.h"

/* Tam sürümde takım modüllerine bağlanır. Çekirdek testlerinde
 * izleme ve ölçüm modülleri olmadan aynı iş kuralları denenir. */
#ifdef SEGFAULT_INTEGRATED
#define core_state(...) monitor_set_state(__VA_ARGS__)
#define core_log(...) logger_log(__VA_ARGS__)
#define core_thread_name(id, out, size) logger_thread_name(id, out, size)
#define core_resource_name(id, out, size) logger_resource_name(id, out, size)
#define core_production(id) metrics_record_production(id)
#define core_consumption(id, final) metrics_record_consumption(id, final)
#define core_wait(id, ns) metrics_record_wait(id, ns)
#define core_trylock(m, t, r) monitor_try_acquire(m, t, r)
#define core_unlock(m, t, r) monitor_release(m, t, r)
#else
/* Yalnızca bağımsız çekirdek derlemesi/testi için. */
#define core_state(id, state, why, res) ((void)(id), (void)(state), (void)(why), (void)(res))
#define core_log(...) ((void)0)
#define core_thread_name(id, out, size) ((void)(id), (void)(out), (void)(size))
#define core_resource_name(id, out, size) ((void)(id), (void)(out), (void)(size))
#define core_production(id) ((void)(id))
#define core_consumption(id, final) ((void)(id), (void)(final))
#define core_wait(id, ns) ((void)(id), (void)(ns))
#define core_trylock(m, t, r) ((void)(t), (void)(r), pthread_mutex_trylock(m))
#define core_unlock(m, t, r) ((void)(t), (void)(r), pthread_mutex_unlock(m))
#endif

#endif
