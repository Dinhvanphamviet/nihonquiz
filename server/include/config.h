/*
 * Tệp: config.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: Cấu trúc cấu hình và API đọc, giải phóng cấu hình server.
 * Bao gồm địa chỉ, cổng, đường dẫn DB/TLS/log và giới hạn kết nối.
 */

#ifndef NIHONQUIZ_CONFIG_H
#define NIHONQUIZ_CONFIG_H
#include "models.h"

#define NQ_MAX_CLIENTS 50u
typedef struct {
    OwnedString host, database_path, certificate_path, private_key_path, log_path, media_root;
    uint16_t port;
    size_t max_clients;
} ServerConfig;

/**
 * Đọc tham số dòng lệnh và áp dụng cấu hình mặc định.
 * @param argc Số phần tử trong argv, gồm tên chương trình.
 * @param argv Mảng tham số dòng lệnh.
 * @param out Cấu hình sở hữu các chuỗi sau khi đọc thành công.
 * @param error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_INVALID_PAYLOAD khi tham số sai, APP_INTERNAL_ERROR khi hết bộ nhớ.
 */
AppErrorCode config_load(int argc, char *const argv[], ServerConfig *out, AppError *);
/**
 * Sao chép cấu hình để ứng dụng sở hữu độc lập.
 * @param source Cấu hình nguồn.
 * @param out Bản sao sở hữu các chuỗi.
 * @return APP_OK hoặc APP_INTERNAL_ERROR khi hết bộ nhớ.
 */
AppErrorCode config_copy(const ServerConfig *source, ServerConfig *out);
/** Giải phóng cấu hình. @param value Cấu hình hoặc NULL. */
void config_free(ServerConfig *value);
#endif
