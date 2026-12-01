/*
 * Tệp: database.h
 * Người phụ trách: Nguyễn Minh Quân
 *
 * Tổng quan: API mở SQLite và các helper quản lý transaction đọc/ghi, commit, rollback.
 * Dùng chung cho các dịch vụ; ánh xạ lỗi SQLite sang mã lỗi ứng dụng.
 */

#ifndef NIHONQUIZ_DATABASE_H
#define NIHONQUIZ_DATABASE_H

#include <sqlite3.h>
#include "errors.h"

sqlite3 *database_open(const char *path);

AppErrorCode database_sqlite_error_code(int sqlite_result);
AppErrorCode database_begin_immediate(sqlite3 *db);
AppErrorCode database_begin_read(sqlite3 *db);
AppErrorCode database_commit(sqlite3 *db);
AppErrorCode database_rollback(sqlite3 *db);

#endif
