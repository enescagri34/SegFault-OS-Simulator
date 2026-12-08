#include <stdio.h>
#include <stdlib.h>

#include "common/types.h"
#include "common/utils.h"

int main(void)
{
    printf("========================================\n");
    printf("       SEGFAULT OS SIMULATOR v0.1\n");
    printf("========================================\n");
    printf("Operating Systems Course Project\n");
    printf("Sakarya University - 2026/2027\n\n");

    /* Ortak zamanlama altyapısının testi */
    uint64_t start = monotonic_time_ns();

    sleep_ms(100);

    uint64_t end = monotonic_time_ns();

    if (start == 0 || end < start) {
        fprintf(stderr, "Timing test failed.\n");
        return EXIT_FAILURE;
    }

    printf("[OK] Timing utilities: %.2f ms\n",
           (double)(end - start) / 1000000.0);

    printf("[OK] Project initialized successfully.\n");
    printf("[INFO] Development version.\n");

    return EXIT_SUCCESS;
}