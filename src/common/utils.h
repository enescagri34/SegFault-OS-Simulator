#ifndef UTILS_H
#define UTILS_H

#include <stdint.h>

/* Milisaniye cinsinden bekleme */
void sleep_ms(unsigned int milliseconds);

/* Monotonik saat bilgisi */
uint64_t monotonic_time_ns(void);

#endif
