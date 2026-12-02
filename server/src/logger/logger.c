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

static bool same_file(const struct stat *log, const char *path)
{
    struct stat input;
    return path != NULL && stat(path, &input) == 0
        && log->st_dev == input.st_dev && log->st_ino == input.st_ino;
}

AppErrorCode logger_open(const ServerConfig *config, Logger **out, AppError *error)
{
    Logger *logger = malloc(sizeof *logger);
    const char *message = "Cannot allocate server logger";
    if (logger != NULL) {
        logger->stream = stderr;
        if (config->log_path.data != NULL) {
            logger->stream = fopen(config->log_path.data, "a");
            message = "Cannot open server log";
            if (logger->stream == NULL) goto fail;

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

fail:
    logger_close(&logger);
    if (error != NULL) *error = (AppError){ .code = APP_INTERNAL_ERROR, .message = message };
    return APP_INTERNAL_ERROR;
}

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

AppErrorCode logger_write(Logger *logger, LogLevel level, LogKind kind,
                          const LogContext *context, StringView message)
{
    static const char *const levels[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    static const char *const kinds[] = { "request", "connection", "session", "deadline", "application" };
    if (logger == NULL || (unsigned)level >= sizeof levels / sizeof levels[0]
        || (unsigned)kind >= sizeof kinds / sizeof kinds[0]
        || message.data == NULL || message.length > 512) return APP_INVALID_PAYLOAD;

    int64_t timestamp = context != NULL && context->timestamp > 0
        ? context->timestamp : clock_unix_seconds();
    if (timestamp < 0) return APP_INTERNAL_ERROR;

    json_t *text = json_stringn(message.data, message.length);
    if (text == NULL) return APP_INTERNAL_ERROR;
    char *escaped = json_dumps(text, JSON_ENCODE_ANY | JSON_ENSURE_ASCII);
    json_decref(text);
    if (escaped == NULL) return APP_INTERNAL_ERROR;

    FILE *stream = logger->stream;
    fprintf(stream, "{\"timestamp\":%" PRId64 ",\"level\":\"%s\",\"kind\":\"%s\"",
            timestamp, levels[level], kinds[kind]);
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
    int flushed = fflush(stream);
    return flushed == 0 && !ferror(stream) ? APP_OK : APP_INTERNAL_ERROR;
}

AppErrorCode logger_request_result(Logger *logger, const LogContext *context, AppErrorCode outcome)
{
    const char *message = outcome == APP_OK ? "OK" : app_error_code_string(outcome);
    LogLevel level = outcome == APP_OK ? LOG_INFO : (outcome == APP_INTERNAL_ERROR ? LOG_ERROR : LOG_WARN);
    return logger_write(logger, level, LOG_REQUEST, context,
                        (StringView){ .data = message, .length = strlen(message) });
}

void logger_close(Logger **value)
{
    if (value == NULL || *value == NULL) return;
    Logger *logger = *value;
    if (logger->stream != NULL && logger->stream != stderr) fclose(logger->stream);
    free(logger);
    *value = NULL;
}
