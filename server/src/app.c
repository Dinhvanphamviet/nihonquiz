#define _POSIX_C_SOURCE 200809L

#include "service_context.h"

#include "database.h"
#include "net.h"
#include "question_bank.h"

#include <signal.h>
#include <stdlib.h>

struct Application {
    ServerConfig config;
    ServiceContext services;
    TlsContext *tls;
    NetServer *network;
    bool ran;
};

/**
 * @brief Mở tài nguyên cho server: cấu hình, SQLite, log, phiên và các dịch vụ dùng chung.
 * @param[in] config Cấu hình nguồn có thể giải phóng sau lời gọi.
 * @param[out] out Ứng dụng sở hữu tài nguyên sau khi khởi tạo thành công.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK khi giao ứng dụng đã sẵn sàng cho bên gọi; lỗi của bước khởi tạo nếu phải
 *   dọn và hủy app.
 */
AppErrorCode app_init(const ServerConfig *config, Application **out, AppError *error)
{
    /* Bước 1: Tạo trạng thái với các con trỏ ban đầu bằng NULL. Nhờ vậy app_shutdown cũng dọn
     * được ứng dụng mới khởi tạo một phần.
     */
    Application *app = calloc(1, sizeof *app);
    const char *message = "Cannot allocate server application";
    AppErrorCode code = APP_INTERNAL_ERROR;
    if (app == NULL) goto fail;

    code = config_copy(config, &app->config);
    if (code != APP_OK) goto fail;
    app->services.config = &app->config;

    /* Bước 2: Mở log trước DB để khi SQLite mở thất bại vẫn có chỗ ghi nguyên nhân. */
    code = logger_open(&app->config, &app->services.logger, error);
    if (code != APP_OK) {
        app_shutdown(&app);
        return code;
    }

    app->services.db = database_open(app->config.database_path.data);
    if (app->services.db == NULL) {
        code = APP_INTERNAL_ERROR;
        message = "Cannot initialize server database";
        logger_write(app->services.logger, LOG_ERROR, LOG_APPLICATION, NULL,
                     (StringView){ "database_open_failed", sizeof "database_open_failed" - 1 });
        goto fail;
    }

    /* Bước 3: Khởi tạo sổ phiên và bộ quản lý lượt tải lên trước khi cho vòng mạng nhận request. */
    code = session_registry_create(&app->services.sessions, error);
    if (code != APP_OK) {
        app_shutdown(&app);
        return code;
    }

    code = bank_upload_registry_create(&NQ_BANK_UPLOAD_DEFAULT_LIMITS, &app->services.bank_uploads, error);
    if (code != APP_OK) {
        app_shutdown(&app);
        return code;
    }

    /* Bước 4: Nếu có cấu hình TLS, tạo ngữ cảnh TLS trước rồi mới gọi socket, bind và listen qua
     * net_server_listen.
     */
    if (app->config.certificate_path.data != NULL || app->config.private_key_path.data != NULL) {
        code = tls_context_create(&app->config, &app->tls, error);
        if (code == APP_OK)
            code = net_server_listen(&app->config, &app->services, app->tls, &app->network, error);
        if (code != APP_OK) {
            app_shutdown(&app);
            return code;
        }
    }

    *out = app;
    app_error_set(error, APP_OK);
    return APP_OK;

fail:
    app_shutdown(&app);
    if (error != NULL) *error = (AppError){ .code = code, .message = message };
    return code;
}

static volatile sig_atomic_t stop_requested;

/**
 * @brief Đặt cờ để vòng chạy server dừng an toàn sau khi nhận tín hiệu.
 * @param[in] signal Tham số chung của giao diện. Hàm này bỏ qua.
 */
static void request_stop(int signal)
{
    (void)signal;
    stop_requested = 1;
}

/**
 * @brief Lặp các lượt I/O TLS cho đến khi có tín hiệu dừng hoặc lỗi vòng mạng.
 * @param[in,out] app Giá trị <code>app</code> của bên gọi, được cập nhật trong lượt này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode run_network(Application *app, AppError *error)
{
    /* Bước 1: SIGINT và SIGTERM đặt cờ dừng. SIGPIPE được bỏ qua để lỗi ghi socket đi theo đường
     * xử lý lỗi I/O.
     */
    struct sigaction stop = { .sa_handler = request_stop };
    struct sigaction ignore = { .sa_handler = SIG_IGN };
    struct sigaction previous[3];
    const int signals[] = { SIGINT, SIGTERM, SIGPIPE };
    size_t installed = 0;
    AppErrorCode code = APP_OK;
    sigemptyset(&stop.sa_mask);
    sigemptyset(&ignore.sa_mask);
    stop_requested = 0;
    for (; installed < sizeof signals / sizeof signals[0]; ++installed) {
        if (sigaction(signals[installed], installed == 2 ? &ignore : &stop, &previous[installed]) != 0) {
            code = APP_INTERNAL_ERROR;
            app_error_set(error, code);
            if (error != NULL) error->message = "Cannot configure server shutdown signals";
            break;
        }
    }
    if (code == APP_OK) {
        code = logger_write(app->services.logger, LOG_INFO, LOG_APPLICATION, NULL,
                            (StringView){ "server_listening", sizeof "server_listening" - 1 });
        if (code != APP_OK) {
            app_error_set(error, code);
            if (error != NULL) error->message = "Cannot write listener startup log";
        }
    }
    /* Bước 2: Chạy vòng select với mức chờ đầu vào là 1000 mili giây. Hạn của timer hoặc của
     * client có thể rút ngắn thời gian chờ.
     */
    while (code == APP_OK && !stop_requested)
        code = net_server_run_once(app->network, 1000, error);

    /* Bước 3: Đóng listener và các socket, rồi phục hồi cấu hình tín hiệu cho những tín hiệu đã
     * đăng ký thành công.
     */
    net_server_destroy(&app->network);
    while (installed > 0) {
        --installed;
        sigaction(signals[installed], &previous[installed], NULL);
    }
    return code;
}

/**
 * @brief Chạy chế độ phục vụ mạng hoặc kiểm tra DB theo cấu hình khởi động.
 * @param[in,out] app Ứng dụng đã khởi tạo.
 * @param[out] error Mô tả lỗi tĩnh, có thể truyền NULL.
 * @return APP_OK hoặc lỗi trạng thái/ghi log.
 */
AppErrorCode app_run(Application *app, AppError *error)
{
    if (app == NULL || app->ran) {
        app_error_set(error, APP_INVALID_STATE);
        return APP_INVALID_STATE;
    }
    /* Đánh dấu chỉ được chạy một lần. server_ready báo khởi tạo xong, còn server_listening được
     * ghi khi thực sự vào chế độ phục vụ mạng.
     */
    app->ran = true;
    AppErrorCode code = logger_write(app->services.logger, LOG_INFO, LOG_APPLICATION, NULL,
                                     (StringView){ "server_ready", sizeof "server_ready" - 1 });
    app_error_set(error, code);
    if (code != APP_OK && error != NULL) error->message = "Cannot write server startup log";
    if (code == APP_OK && app->network != NULL) return run_network(app, error);
    return code;
}

/**
 * @brief Dừng kết nối và giải phóng tài nguyên ứng dụng theo thứ tự sở hữu.
 * @param[in,out] value Giá trị <code>value</code> của bên gọi, được cập nhật trong lượt này.
 */
void app_shutdown(Application **value)
{
    if (value == NULL || *value == NULL) return;
    Application *app = *value;
    /* Đóng mạng trước TLS và sổ phiên vì khi dọn từng kết nối, server vẫn cần chúng để gỡ liên
     * kết và ghi log.
     */
    net_server_destroy(&app->network);
    tls_context_destroy(&app->tls);
    bank_upload_registry_destroy(&app->services.bank_uploads);
    session_registry_destroy(&app->services.sessions);
    if (app->services.db != NULL) {
        sqlite3_close_v2(app->services.db);
        logger_write(app->services.logger, LOG_INFO, LOG_APPLICATION, NULL,
                     (StringView){ "server_stopped", sizeof "server_stopped" - 1 });
    }
    logger_close(&app->services.logger);
    config_free(&app->config);
    free(app);
    *value = NULL;
}
