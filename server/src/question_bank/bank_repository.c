/* T09.2.2 - Đinh Văn Phạm Việt: SQL danh mục admin trên schema v6. */
#include "bank_internal.h"
#include <stdlib.h>
#include <string.h>

/** Ánh xạ lỗi ràng buộc tên chủ đề, không trả thông báo SQL cho caller. */
static AppErrorCode db_result(sqlite3 *db, int rc, bool input)
{
    if (rc == SQLITE_DONE || rc == SQLITE_OK) return APP_OK;
    int extended = sqlite3_extended_errcode(db);
    if (input && (rc & 0xff) == SQLITE_CONSTRAINT && (extended == SQLITE_CONSTRAINT_UNIQUE || extended == SQLITE_CONSTRAINT_CHECK
        || extended == SQLITE_CONSTRAINT_NOTNULL)) return APP_INVALID_PAYLOAD;
    return database_sqlite_error_code(rc);
}

/** Sao chép ID/tên từ statement trước khi finalize. */
static AppErrorCode read_topic(sqlite3_stmt *stmt, Topic *out)
{
    out->id = sqlite3_column_int64(stmt, 0);
    const char *name = (const char *)sqlite3_column_text(stmt, 1);
    int bytes = sqlite3_column_bytes(stmt, 1);
    if (!bank_id(out->id) || !name || bytes <= 0 || memchr(name, 0, (size_t)bytes)) return APP_INTERNAL_ERROR;
    if ((size_t)bytes > NQ_MAX_FRAME_BYTES) return APP_PAYLOAD_TOO_LARGE;
    out->name.data = malloc((size_t)bytes + 1);
    if (!out->name.data) return APP_INTERNAL_ERROR;
    memcpy(out->name.data, name, (size_t)bytes);
    out->name.data[bytes] = 0;
    out->name.length = (size_t)bytes;
    return APP_OK;
}

AppErrorCode bank_topics_page_tx(sqlite3 *db, const Pagination *page, TopicPage *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || !bank_page_valid(page)) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: LIMIT + 1 để xác định has_more, không dùng COUNT riêng ngoài snapshot. */
    TopicPage result = {.page = *page, .items = calloc((size_t)page->limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(db, "SELECT id,name FROM topics ORDER BY id DESC LIMIT ?1 OFFSET ?2", -1, &stmt, NULL) : SQLITE_NOMEM;
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, page->limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, page->offset);
    AppErrorCode code = db_result(db, rc, false);
    /* Bước 2: sao chép tối đa limit chủ đề; dòng thừa chỉ dùng làm dấu còn trang sau. */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (result.count == (size_t)page->limit) { result.has_more = true; rc = SQLITE_DONE; break; }
        code = read_topic(stmt, &result.items[result.count]);
        if (code == APP_OK) ++result.count;
        else topic_free(&result.items[result.count]);
    }
    if (code == APP_OK) code = db_result(db, rc, false);
    /* Bước 3: trả dữ liệu độc lập với statement; lỗi dọn toàn bộ phần đã cấp phát. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else topic_page_free(&result);
    return bank_error(error, code);
}

/** INSERT/UPDATE có RETURNING; mọi thay đổi vẫn thuộc transaction caller. */
static AppErrorCode topic_write(sqlite3 *db, int64_t id, StringView input, Topic *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || (id && !bank_id(id))) return bank_error(error, APP_INVALID_PAYLOAD);
    StringView name = {0};
    AppErrorCode code = bank_name_normalize(input, &name);
    if (code != APP_OK) return bank_error(error, code);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, id ? "UPDATE topics SET name=?1 WHERE id=?2 RETURNING id,name"
        : "INSERT INTO topics(name) VALUES(?1) RETURNING id,name", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 1, name.data, name.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK && id) rc = sqlite3_bind_int64(stmt, 2, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    Topic result = {0};
    if (rc == SQLITE_ROW) {
        code = read_topic(stmt, &result);
        if (code == APP_OK) code = db_result(db, sqlite3_step(stmt), true);
    } else code = rc == SQLITE_DONE ? APP_INVALID_PAYLOAD : db_result(db, rc, true);
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else topic_free(&result);
    return bank_error(error, code);
}

AppErrorCode bank_topic_insert_tx(sqlite3 *db, StringView name, Topic *out, AppError *error)
{ return topic_write(db, 0, name, out, error); }

AppErrorCode bank_topic_update_tx(sqlite3 *db, int64_t id, StringView name, Topic *out, AppError *error)
{
    if (!bank_id(id)) return bank_error(error, APP_INVALID_PAYLOAD);
    return topic_write(db, id, name, out, error);
}

/** Tra enum từ chuỗi catalog, không chấp nhận chuỗi tùy ý từ DB. */
static int lookup(const char *text, const char *const *names, size_t count)
{
    if (text) for (size_t i = 0; i < count; ++i) if (!strcmp(text, names[i])) return (int)i;
    return -1;
}

/** Dùng bảng tên công khai của models, không phụ thuộc nội bộ bộ ghép đề. */
static QuestionType type_code(const char *text)
{
    if (text) for (QuestionType type = QUESTION_KANJI_READING; type <= QUESTION_LISTENING_INTEGRATED; ++type)
        if (!strcmp(text, question_type_string(type))) return type;
    return QUESTION_TYPE_NONE;
}

AppErrorCode bank_type_catalog_tx(sqlite3 *db, BankTypeCatalog *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: đọc catalog gốc và các cấp, không JOIN kho câu hỏi/nhóm sẵn sàng. */
    BankTypeCatalog result = {.items = calloc(QUESTION_LISTENING_INTEGRATED, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(db,
        "SELECT t.code,t.category,t.position,t.option_count,t.selection_unit,l.jlpt_level "
        "FROM jlpt_question_types t LEFT JOIN jlpt_level_question_types l ON l.question_type=t.code "
        "ORDER BY t.position,l.jlpt_level", -1, &stmt, NULL) : SQLITE_NOMEM;
    AppErrorCode code = db_result(db, rc, false);
    /* Bước 2: gom các dòng cùng dạng thành một DTO, kiểm tra enum và miền số. */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        QuestionType type = type_code((const char *)sqlite3_column_text(stmt, 0));
        int category = lookup((const char *)sqlite3_column_text(stmt, 1), bank_categories, 4);
        int unit = lookup((const char *)sqlite3_column_text(stmt, 4), bank_units, 2);
        int64_t position = sqlite3_column_int64(stmt, 2), options = sqlite3_column_int64(stmt, 3);
        if (type == QUESTION_TYPE_NONE || category < 0 || unit < 0 || !bank_id(position) || (options != 3 && options != 4)) {
            code = APP_INTERNAL_ERROR; break;
        }
        if (!result.count || result.items[result.count - 1].code != type) {
            if (result.count == QUESTION_LISTENING_INTEGRATED) { code = APP_INTERNAL_ERROR; break; }
            result.items[result.count++] = (BankType){.code = type, .category = (Category)category,
                .position = position, .option_count = options, .selection_unit = (SelectionUnit)unit};
        }
        /* Bước 3: tích lũy levels N1..N5 theo thứ tự SQL, tối đa năm cấp. */
        BankType *item = &result.items[result.count - 1];
        if (sqlite3_column_type(stmt, 5) != SQLITE_NULL) {
            int level = lookup((const char *)sqlite3_column_text(stmt, 5), bank_levels + 1, 5) + 1;
            if (!level || item->level_count == 5) { code = APP_INTERNAL_ERROR; break; }
            item->levels[item->level_count++] = (JlptLevel)level;
        }
    }
    if (code == APP_OK) code = db_result(db, rc, false);
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else bank_type_catalog_free(&result);
    return bank_error(error, code);
}
