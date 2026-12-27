/**
 * @file logger.c
 * @author Nguyễn Minh Quân
 * @brief Ghi log JSON, ngữ cảnh request, kết quả xử lý và vòng đời logger.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Ghi log JSON, ngữ cảnh request, kết quả xử lý và vòng đời logger.
 */

#define _POSIX_C_SOURCE 200809L

#include "logger.h"
#include "clock.h"

#include <inttypes.h>
#include <jansson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

struct Logger {
    FILE *stream;
};

/**
 * @brief So xem có trùng <code>file</code>.
 * @par Luồng gọi
 * logger_open() → same_file().
 *
 * @par Các bước xử lý
 * Bước 1: Đọc stat của đường dẫn được truyền vào.
 * Bước 2: So thiết bị và inode với file log để phát hiện hai đường dẫn trỏ cùng tệp.
 *
 * @param[in] log Giá trị <code>log</code> do bên gọi truyền vào.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 * @return true khi giống nhau <code>file</code>; false khi không thỏa điều kiện đó.
 */
static bool same_file(const struct stat *log, const char *path)
{
    struct stat input;
    return path != NULL && stat(path, &input) == 0
        && log->st_dev == input.st_dev && log->st_ino == input.st_ino;
}

/**
 * @brief Mở log JSON theo dòng, mặc định dùng stderr.
 * @par Luồng gọi
 * app_init() → logger_open().
 *
 * @param[in] config Cấu hình đường dẫn log.
 * @param[out] out Logger dùng đến khi gọi logger_close.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK hoặc APP_INTERNAL_ERROR khi mở log thất bại.
 */
AppErrorCode logger_open(const ServerConfig *config, Logger **out, AppError *error)
{
    /* Bước 1: Dùng stderr làm mặc định. Nếu có đường dẫn log, fopen với "a" ghi nối vào cuối tệp. */
    Logger *logger = malloc(sizeof *logger);
    const char *message = "Cannot allocate server logger";
    if (logger != NULL) {
        logger->stream = stderr;
        if (config->log_path.data != NULL) {
            logger->stream = fopen(config->log_path.data, "a");
            message = "Cannot open server log";
            if (logger->stream == NULL) goto fail;

            /* Bước 2: So thiết bị và inode của log với DB và tệp TLS. Hai đường dẫn khác chữ vẫn
             * có thể trỏ cùng tệp, nên phải kiểm tra tệp đã mở.
             */
            struct stat log;
            if (fstat(fileno(logger->stream), &log) != 0
                || same_file(&log, config->database_path.data)
                || same_file(&log, config->certificate_path.data)
                || same_file(&log, config->private_key_path.data)) {
                message = "Log must be separate from the database and TLS files";
                goto fail;
            }
        }
        *out = logger;
        app_error_set(error, APP_OK);
        return APP_OK;
    }

/* Bước 3: Nếu mở hoặc kiểm tra thất bại, đóng tài nguyên đã có và trả APP_INTERNAL_ERROR cho bước
 * khởi động.
 */
fail:
    logger_close(&logger);
    if (error != NULL) *error = (AppError){ .code = APP_INTERNAL_ERROR, .message = message };
    return APP_INTERNAL_ERROR;
}

/**
 * @brief Ghi log cho <code>is</code> ID.
 * @par Luồng gọi
 * logger_write() → is_log_id().
 *
 * @par Các bước xử lý
 * Bước 1: Từ chối ID rỗng hoặc dài quá giới hạn.
 * Bước 2: Duyệt từng ký tự và chỉ chấp nhận tập ký tự ID quy định.
 *
 * @param[in] value Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @return true khi <code>is</code> <code>log</code> ID; false khi không thỏa điều kiện đó.
 */
static bool is_log_id(StringView value)
{
    if (value.data == NULL || value.length == 0 || value.length > 64) return false;
    for (size_t i = 0; i < value.length; ++i) {
        char c = value.data[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
              || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

/**
 * @brief Ghi một sự kiện JSON vào log với metadata đã lọc.
 * @par Luồng gọi
 * logger_request_result() → logger_write().
 *
 * @param[in] logger Logger đang mở.
 * @param[in] level Mức log.
 * @param[in] kind Nhóm sự kiện.
 * @param[in] context Metadata đã xác thực hoặc NULL. Dùng 0 để lấy thời gian hiện tại.
 * @param[in] message Thông báo UTF-8 tối đa 512 byte. Không đưa payload, lỗi thô hay
 *   credential.
 * @return APP_OK, APP_INVALID_PAYLOAD khi tham số sai, hoặc APP_INTERNAL_ERROR khi ghi thất
 *   bại.
 */
AppErrorCode logger_write(Logger *logger, LogLevel level, LogKind kind,
                          const LogContext *context, StringView message)
{
    static const char *const levels[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    static const char *const kinds[] = { "request", "connection", "session", "deadline", "application" };
    if (logger == NULL || (unsigned)level >= sizeof levels / sizeof levels[0]
        || (unsigned)kind >= sizeof kinds / sizeof kinds[0]
        || message.data == NULL || message.length > 512) return APP_INVALID_PAYLOAD;

    /* Bước 1: Dùng thời điểm do nơi gọi cung cấp nếu hợp lệ. Nếu không, lấy thời gian Unix theo
     * giây tại lúc ghi.
     */
    int64_t timestamp = context != NULL && context->timestamp > 0
        ? context->timestamp : clock_unix_seconds();
    if (timestamp < 0) return APP_INTERNAL_ERROR;

    /* Bước 2: json_stringn nhận đúng số byte của thông báo. json_dumps thoát ký tự đặc biệt để
     * mỗi sự kiện chiếm một dòng JSON.
     */
    json_t *text = json_stringn(message.data, message.length);
    if (text == NULL) return APP_INTERNAL_ERROR;
    char *escaped = json_dumps(text, JSON_ENCODE_ANY | JSON_ENSURE_ASCII);
    json_decref(text);
    if (escaped == NULL) return APP_INTERNAL_ERROR;

    FILE *stream = logger->stream;
    fprintf(stream, "{\"timestamp\":%" PRId64 ",\"level\":\"%s\",\"kind\":\"%s\"",
            timestamp, levels[level], kinds[kind]);
    /* Bước 3: Chỉ thêm các trường metadata đã định nghĩa. ID yêu cầu và action được kiểm tra ký
     * tự trước khi in trực tiếp.
     */
    if (context != NULL) {
        if (context->connection.id != 0)
            fprintf(stream, ",\"connection_id\":%" PRIu64 ",\"connection_generation\":%" PRIu64,
                    context->connection.id, context->connection.generation);
        if (is_log_id(context->request_id))
            fprintf(stream, ",\"request_id\":\"%.*s\"", (int)context->request_id.length, context->request_id.data);
        if (is_log_id(context->action))
            fprintf(stream, ",\"action\":\"%.*s\"", (int)context->action.length, context->action.data);
        if (context->user_id.has_value)
            fprintf(stream, ",\"user_id\":%" PRId64, context->user_id.value);
        if (context->exam_id.has_value)
            fprintf(stream, ",\"exam_id\":%" PRId64, context->exam_id.value);
    }
    fprintf(stream, ",\"message\":%s}\n", escaped);
    free(escaped);
    /* Bước 4: Đẩy dữ liệu khỏi bộ đệm FILE để có thể theo dõi log ngay. Trả lỗi nếu fflush thất
     * bại hoặc stream đã báo lỗi.
     */
    int flushed = fflush(stream);
    return flushed == 0 && !ferror(stream) ? APP_OK : APP_INTERNAL_ERROR;
}

/**
 * @brief Ghi kết quả request với mã yêu cầu và mã lỗi cố định.
 * @par Luồng gọi
 * respond() → logger_request_result().
 *
 * @par Các bước xử lý
 * Bước 1: Ghi sự kiện JSON vào logger (logger_write).
 *
 * @param[in] logger Logger đang mở.
 * @param[in] context Metadata của request hoặc NULL.
 * @param[in] outcome Mã kết quả nội bộ.
 * @return Kết quả ghi log từ logger_write.
 */
AppErrorCode logger_request_result(Logger *logger, const LogContext *context, AppErrorCode outcome)
{
    /* Dùng mã kết quả do server định nghĩa làm nội dung log. Ví dụ PING thành công ghi OK và
     * INFO, còn APP_INTERNAL_ERROR ghi ERROR.
     */
    const char *message = outcome == APP_OK ? "OK" : app_error_code_string(outcome);
    LogLevel level = outcome == APP_OK ? LOG_INFO : (outcome == APP_INTERNAL_ERROR ? LOG_ERROR : LOG_WARN);
    return logger_write(logger, level, LOG_REQUEST, context,
                        (StringView){ .data = message, .length = strlen(message) });
}

/**
 * @brief Đóng log và đặt con trỏ về NULL.
 * @par Luồng gọi
 * logger_open() → logger_close().
 *
 * @par Các bước xử lý
 * Bước 1: Giải phóng vùng nhớ đang sở hữu (free).
 *
 * @param[in,out] value Giá trị <code>value</code> của bên gọi, được cập nhật trong lượt này.
 */
void logger_close(Logger **value)
{
    if (value == NULL || *value == NULL) return;
    Logger *logger = *value;
    /* Chỉ đóng stream do logger tự mở. stderr được dùng chung cho tiến trình nên để hệ điều hành
     * quản lý.
     */
    if (logger->stream != NULL && logger->stream != stderr) fclose(logger->stream);
    free(logger);
    *value = NULL;
}
