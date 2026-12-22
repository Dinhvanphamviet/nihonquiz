#include "service_context.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief In cú pháp tham số của server vào luồng được chỉ định.
 * @param[in,out] stream Luồng tệp hoặc luồng in đã mở do bên gọi cung cấp; hàm cập nhật phần
 *   trạng thái liên quan.
 * @param[in] program Chuỗi hoặc dãy byte <code>program</code> do bên gọi cung cấp.
 */
static void print_usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s [database-path] [--host HOST] [--port PORT] [--db PATH]\n"
            "       [--tls-cert PATH --tls-key PATH] [--log PATH] [--media-root PATH]\n"
            "       [--max-clients COUNT]\n", program);
}

/**
 * @brief Đọc cấu hình dòng lệnh, khởi tạo NihonQuiz và chạy server đến khi dừng.
 * @param[in] argc Số đối số của tiến trình, tính cả tên chương trình.
 * @param[out] argv Mảng chuỗi từ dòng lệnh; argv[0] là tên chương trình.
 * @return EXIT_SUCCESS khi in trợ giúp hoặc app kết thúc bình thường. EXIT_FAILURE khi đọc
 *   cấu hình, khởi tạo hoặc chạy app gặp lỗi.
 */
int main(int argc, char **argv)
{
    /* Bước 1: Nếu người dùng chỉ yêu cầu trợ giúp, in cú pháp rồi thoát ngay. */
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        print_usage(stdout, argv[0]);
        return EXIT_SUCCESS;
    }

    /* Bước 2: Đọc cấu hình từ argv. Để cấu hình và con trỏ app rỗng trước khi các hàm khởi tạo
     * ghi kết quả.
     */
    ServerConfig config = {0};
    Application *app = NULL;
    AppError error = {0};
    if (config_load(argc, argv, &config, &error) != APP_OK) {
        fprintf(stderr, "%s\n", error.message);
        print_usage(stderr, argv[0]);
        return EXIT_FAILURE;
    }

    /* Bước 3: Khởi tạo tài nguyên. Chỉ vào vòng chạy khi khởi tạo trả APP_OK. */
    AppErrorCode code = app_init(&config, &app, &error);
    /* app_init đã mở tài nguyên theo cấu hình. app_run chạy vòng mạng nếu có listener, hoặc hoàn
     * tất kiểm tra DB nếu chạy chế độ chỉ kiểm tra.
     */
    if (code == APP_OK) code = app_run(app, &error);
    if (code != APP_OK) fprintf(stderr, "%s\n", error.message);
    else if (config.certificate_path.data == NULL)
        printf("NihonQuiz database ready: %s\n", config.database_path.data);

    /* Bước 4: app_shutdown nhận địa chỉ con trỏ để dọn app và đặt nó về NULL. Sau đó mới giải
     * phóng cấu hình ở main.
     */
    app_shutdown(&app);
    config_free(&config);
    return code == APP_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
