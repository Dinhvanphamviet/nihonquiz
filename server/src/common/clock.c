#define _POSIX_C_SOURCE 200809L

#include "clock.h"

#include <time.h>

int64_t clock_unix_seconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0) return -1;
    return (int64_t)now.tv_sec;
}

int64_t clock_monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0
        || now.tv_sec > (INT64_MAX - 999) / 1000) return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}
