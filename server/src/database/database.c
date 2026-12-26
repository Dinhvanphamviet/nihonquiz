#include "database.h"

#include <stdio.h>

enum {
    MIN_SQLITE_VERSION = 3038000,
    SCHEMA_VERSION = 7
};

/**
 * @brief Mở SQLite đọc ghi, bật khóa ngoại và kiểm tra phiên bản schema.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 * @return Kết nối SQLite do bên gọi đóng khi dùng xong; NULL khi không mở hoặc không xác minh
 *   được schema.
 */
sqlite3 *database_open(const char *path)
{
    /* Dừng khởi động nếu SQLite thiếu phiên bản tối thiểu mà schema và truy vấn yêu cầu. */
    if (sqlite3_libversion_number() < MIN_SQLITE_VERSION) {
        fprintf(stderr, "SQLite 3.38 or newer is required (found %s).\n",
                sqlite3_libversion());
        return NULL;
    }

    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, NULL);
    /* Đóng cả handle mở dở hoặc chỉ đọc vì server cần cập nhật dữ liệu trên kết nối này. */
    if (rc != SQLITE_OK || sqlite3_db_readonly(db, "main") != 0) {
        fprintf(stderr, "Cannot open writable database '%s': %s\n", path,
                rc == SQLITE_OK ? "read-only database" : sqlite3_errstr(rc));
        sqlite3_close(db);
        return NULL;
    }

    int foreign_keys = 0;
    rc = sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_FKEY, 1, &foreign_keys);
    /* Từ chối kết nối nếu chưa bật được khóa ngoại để tránh ghi dữ liệu mất liên kết. */
    if (rc != SQLITE_OK || foreign_keys != 1) {
        fprintf(stderr, "Cannot enable SQLite foreign keys for '%s'.\n", path);
        sqlite3_close(db);
        return NULL;
    }

    sqlite3_stmt *version = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    rc = sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &version, NULL);
    if (rc == SQLITE_OK) {
        rc = sqlite3_step(version);
    }
    const int schema_version = rc == SQLITE_ROW ? sqlite3_column_int(version, 0) : -1;
    /* Bước 2: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(version);
    /* Không mở DB có schema khác phiên bản yêu cầu. Giá trị -1 biểu thị không đọc được phiên bản. */
    if (schema_version != SCHEMA_VERSION) {
        fprintf(stderr, "Database '%s' has schema version %d (expected %d).\n",
                path, schema_version, SCHEMA_VERSION);
        sqlite3_close(db);
        return NULL;
    }

    /* Các view JSON tạo chỉ mục tạm và đọc lại các trang dữ liệu kho.
     * Giữ chúng trong RAM, nhất là khi WSL mở DB ở /mnt/c.
     * cache_size âm đặt giới hạn theo KiB, ở đây là 32 MiB.
     * Cấu hình chỉ áp dụng cho kết nối này và giữ nguyên schema cùng cơ chế ghi bền vững. */
    /* Nếu cấu hình bộ nhớ làm việc thất bại, đóng kết nối và báo lỗi khởi động. */
    if (sqlite3_exec(db, "PRAGMA cache_size=-32768; PRAGMA temp_store=MEMORY",
                     NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "Cannot configure SQLite working memory for '%s'.\n", path);
        sqlite3_close(db);
        return NULL;
    }

    return db;
}

/**
 * @brief Đổi mã SQLite sang mã lỗi chung của ứng dụng.
 * @param[in] rc Mã trạng thái do SQLite hoặc thao tác ngay trước đó trả về.
 * @return APP_OK cho SQLITE_OK, APP_SERVER_BUSY cho SQLITE_BUSY hoặc SQLITE_LOCKED,
 *   APP_INTERNAL_ERROR cho các mã khác.
 */
AppErrorCode database_sqlite_error_code(int rc)
{
    switch (rc & 0xff) {
    case SQLITE_OK: return APP_OK;
    /* SQLite đang bận hoặc bị khóa có thể thử lại sau. Không biến lỗi I/O thành trạng thái bận. */
    case SQLITE_BUSY:
    case SQLITE_LOCKED: return APP_SERVER_BUSY;
    default: return APP_INTERNAL_ERROR;
    }
}

/**
 * @brief Bắt đầu <code>database</code>.
 * @param[in,out] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác
 *   này.
 * @param[in] sql Chuỗi SQL do bên gọi chọn cho truy vấn này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_INVALID_STATE khi trạng thái hiện tại không cho phép; mã từ bước được gọi nếu
 *   lỗi phát sinh ở đó.
 */
static AppErrorCode database_begin(sqlite3 *db, const char *sql)
{
    if (db == NULL) return APP_INTERNAL_ERROR;
    /* Không mở giao dịch lồng vì bên gọi có thể đang giữ các thay đổi chưa commit. */
    if (!sqlite3_get_autocommit(db)) return APP_INVALID_STATE;
    return database_sqlite_error_code(sqlite3_exec(db, sql, NULL, NULL, NULL));
}

/**
 * @brief Bắt đầu <code>database</code> <code>immediate</code>.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode database_begin_immediate(sqlite3 *db)
{
    return database_begin(db, "BEGIN IMMEDIATE");
}

/**
 * @brief Đọc <code>database</code> <code>begin</code>.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode database_begin_read(sqlite3 *db)
{
    return database_begin(db, "BEGIN DEFERRED");
}

/**
 * @brief Chốt transaction đang mở để cập nhật được nhìn thấy ở các request sau.
 * @param[in,out] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác
 *   này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_INVALID_STATE khi trạng thái hiện tại không cho phép; mã từ bước được gọi nếu
 *   lỗi phát sinh ở đó.
 */
AppErrorCode database_commit(sqlite3 *db)
{
    if (db == NULL) return APP_INTERNAL_ERROR;
    /* Không có giao dịch đang mở thì không báo commit thành công. */
    if (sqlite3_get_autocommit(db)) return APP_INVALID_STATE;
    return database_sqlite_error_code(sqlite3_exec(db, "COMMIT", NULL, NULL, NULL));
}

/**
 * @brief Hủy transaction đang mở. Nếu đã ở chế độ tự commit thì không cần hủy.
 * @param[in,out] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác
 *   này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode database_rollback(sqlite3 *db)
{
    if (db == NULL) return APP_INTERNAL_ERROR;
    /* Nếu SQLite đã tự hủy giao dịch, không gửi ROLLBACK lần nữa làm che lỗi gốc. */
    if (sqlite3_get_autocommit(db)) return APP_OK;
    return database_sqlite_error_code(sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL));
}
