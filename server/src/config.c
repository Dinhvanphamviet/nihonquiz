#include "config.h"

#include <stdlib.h>
#include <string.h>

/**
 * @brief Sao chép chuỗi.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @return true khi hoàn thành việc đọc hoặc ghi được yêu cầu; false khi không thể hoàn thành.
 */
static bool copy_string(OwnedString *out, const char *text)
{
    if (text == NULL) return true;
    size_t length = strlen(text);
    char *copy = malloc(length + 1);
    if (copy == NULL) return false;
    memcpy(copy, text, length + 1);
    *out = (OwnedString){ .data = copy, .length = length };
    return true;
}

/**
 * @brief Sao chép cấu hình để ứng dụng sở hữu độc lập.
 * @param[in] source Cấu hình nguồn.
 * @param[out] out Bản sao sở hữu các chuỗi.
 * @return APP_OK hoặc APP_INTERNAL_ERROR khi hết bộ nhớ.
 */
AppErrorCode config_copy(const ServerConfig *source, ServerConfig *out)
{
    ServerConfig copy = { .port = source->port, .max_clients = source->max_clients };
    if (!copy_string(&copy.host, source->host.data)
        || !copy_string(&copy.database_path, source->database_path.data)
        || !copy_string(&copy.certificate_path, source->certificate_path.data)
        || !copy_string(&copy.private_key_path, source->private_key_path.data)
        || !copy_string(&copy.log_path, source->log_path.data)
        || !copy_string(&copy.media_root, source->media_root.data)) {
        config_free(&copy);
        return APP_INTERNAL_ERROR;
    }
    *out = copy;
    return APP_OK;
}

/**
 * @brief Tách và kiểm tra giá trị số.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @param[in] maximum Cận trên của khoảng cần kiểm tra.
 * @return Giá trị số đã tính cho <code>parse</code> giá trị số.
 */
static unsigned parse_number(const char *text, unsigned maximum)
{
    unsigned value = 0;
    for (; *text != '\0'; ++text) {
        if (*text < '0' || *text > '9') return 0;
        value = value * 10 + (unsigned)(*text - '0');
        if (value > maximum) return 0;
    }
    return value;
}

/**
 * @brief Đọc tham số dòng lệnh và áp dụng cấu hình mặc định.
 * @param[in] argc Số phần tử trong argv, gồm tên chương trình.
 * @param[in] argv Mảng tham số dòng lệnh.
 * @param[out] out Cấu hình sở hữu các chuỗi sau khi đọc thành công.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_INVALID_PAYLOAD khi tham số sai, APP_INTERNAL_ERROR khi hết bộ nhớ.
 */
AppErrorCode config_load(int argc, char *const argv[], ServerConfig *out, AppError *error)
{
    ServerConfig parsed = {
        .host = { .data = "127.0.0.1" },
        .database_path = { .data = "data/nihonquiz.sqlite" },
        .media_root = { .data = "sql" },
        .port = 8443,
        .max_clients = NQ_MAX_CLIENTS,
    };
    const struct { const char *name; OwnedString *value; } text_options[] = {
        { "--host", &parsed.host },
        { "--db", &parsed.database_path },
        { "--tls-cert", &parsed.certificate_path },
        { "--tls-key", &parsed.private_key_path },
        { "--log", &parsed.log_path },
        { "--media-root", &parsed.media_root },
    };
    bool database_set = false;
    const char *reason = NULL;

    for (int i = 1; i < argc; ++i) {
        const char *option = argv[i];
        if (option[0] != '-' && i == 1 && option[0] != '\0') {
            parsed.database_path.data = argv[i];
            database_set = true;
            continue;
        }
        if (i + 1 == argc || argv[i + 1][0] == '\0' || strncmp(argv[i + 1], "--", 2) == 0) {
            reason = "Expected a value for each server option";
            break;
        }
        char *value = argv[++i];
        if (strcmp(option, "--port") == 0) {
            parsed.port = (uint16_t)parse_number(value, UINT16_MAX);
            if (parsed.port == 0) reason = "Port must be an integer from 1 to 65535";
        } else if (strcmp(option, "--max-clients") == 0) {
            parsed.max_clients = parse_number(value, NQ_MAX_CLIENTS);
            if (parsed.max_clients == 0) reason = "Client limit must be an integer from 1 to 50";
        } else {
            size_t index = 0;
            while (index < sizeof text_options / sizeof text_options[0]
                   && strcmp(option, text_options[index].name) != 0) ++index;
            if (index == sizeof text_options / sizeof text_options[0]) {
                reason = "Unknown server option";
            } else if (text_options[index].value == &parsed.database_path && database_set) {
                reason = "Specify the database path only once";
            } else {
                text_options[index].value->data = value;
                if (text_options[index].value == &parsed.database_path) database_set = true;
            }
        }
        if (reason != NULL) break;
    }

    if (reason == NULL && (parsed.certificate_path.data == NULL) != (parsed.private_key_path.data == NULL))
        reason = "Supply both --tls-cert and --tls-key";
    if (reason != NULL) {
        if (error != NULL) *error = (AppError){ .code = APP_INVALID_PAYLOAD, .message = reason };
        return APP_INVALID_PAYLOAD;
    }

    AppErrorCode code = config_copy(&parsed, out);
    app_error_set(error, code);
    if (code != APP_OK && error != NULL) error->message = "Cannot allocate server configuration";
    return code;
}
