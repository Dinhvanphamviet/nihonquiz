/*
 * Tệp: clock.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: API lấy thời gian UTC và thời gian đơn điệu.
 * Dùng cho deadline, dữ liệu giao thức, heartbeat và timeout của server.
 */

#ifndef NIHONQUIZ_CLOCK_H
#define NIHONQUIZ_CLOCK_H
#include <stdint.h>

/** Lấy thời gian UTC. @return Giây Unix hoặc -1 khi lỗi. */
int64_t clock_unix_seconds(void);
/** Lấy thời gian đơn điệu. @return Mili giây hoặc -1 khi lỗi. */
int64_t clock_monotonic_ms(void);
#endif
