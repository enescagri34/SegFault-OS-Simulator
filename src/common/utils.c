#include "utils.h"
#include <time.h>
#include <errno.h>

/* Milisaniye cinsinden bekleme sağlar. */
void sleep_ms(unsigned int milliseconds)
{
    struct timespec duration;

    duration.tv_sec = milliseconds / 1000;
    duration.tv_nsec = (long)(milliseconds % 1000) * 1000000L;

    while (nanosleep(&duration, &duration) == -1 &&
           errno == EINTR) {
        /* Kesinti durumunda kalan süre kadar bekle. */
    }
}

/* Monotonik saat üzerinden nanosaniye bilgisi döndürür. */
uint64_t monotonic_time_ns(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0;
    }

    return (uint64_t)now.tv_sec * 1000000000ULL
           + (uint64_t)now.tv_nsec;
}
