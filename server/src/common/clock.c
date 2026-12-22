#define _POSIX_C_SOURCE 200809L

#include "clock.h"

#include <time.h>

/**
 * @brief Lấy thời gian UTC theo giây để đối chiếu giờ thi và phiên.
 * @return Số giây Unix khi đọc được đồng hồ; -1 nếu không đọc được.
 */
int64_t clock_unix_seconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0) return -1;
    return (int64_t)now.tv_sec;
}

/**
 * @brief Lấy số mili giây đơn điệu để tính thời gian chờ I/O.
 * @return Số mili giây từ đồng hồ đơn điệu; -1 nếu không đọc được.
 */
int64_t clock_monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0
        || now.tv_sec > (INT64_MAX - 999) / 1000) return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}
