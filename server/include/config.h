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

AppErrorCode config_load(int argc, char *const argv[], ServerConfig *out, AppError *);
void config_free(ServerConfig *value);
#endif
