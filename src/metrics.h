#ifndef METRICS_H
#define METRICS_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

int metrics_init(size_t thread_count);

void metrics_destroy(void);

void metrics_record_production(size_t thread_id);

void metrics_record_consumption(size_t thread_id,
                                bool final_consumption);

void metrics_record_wait(size_t thread_id,
                         uint64_t duration_ns);

void metrics_record_deadlock(void);

void metrics_print_summary(double elapsed_seconds);

#endif
