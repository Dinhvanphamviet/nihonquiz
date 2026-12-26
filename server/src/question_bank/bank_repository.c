/* T09.2.2–T09.2.5 - Đinh Văn Phạm Việt: SQL danh mục, đọc và bật/tắt ngân hàng admin trên DB v6. */
#include "bank_internal.h"
#include "exam_plan.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief Ánh xạ lỗi ràng buộc tên chủ đề, không trả thông báo SQL cho bên gọi.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] rc Mã trạng thái do SQLite hoặc thao tác ngay trước đó trả về.
 * @param[in] input Giá trị <code>input</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode db_result(sqlite3 *db, int rc, bool input)
{
    /*
     * Bước 1: Coi SQLITE_DONE/SQLITE_OK là thành công, còn lại đọc mã lỗi mở rộng của DB.
     * Bước 2: Với thao tác nhận input, đổi UNIQUE/CHECK/NOTNULL constraint thành lỗi payload; lỗi khác
     * dùng ánh xạ SQLite chung.
     */
    if (rc == SQLITE_DONE || rc == SQLITE_OK) return APP_OK;
    int extended = sqlite3_extended_errcode(db);
    if (input && (rc & 0xff) == SQLITE_CONSTRAINT && (extended == SQLITE_CONSTRAINT_UNIQUE || extended == SQLITE_CONSTRAINT_CHECK
        || extended == SQLITE_CONSTRAINT_NOTNULL)) return APP_INVALID_PAYLOAD;
    return database_sqlite_error_code(rc);
}

/**
 * @brief Sao chép ID/tên từ statement trước khi finalize.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
static AppErrorCode read_topic(sqlite3_stmt *stmt, Topic *out)
{
    /*
     * Bước 1: Đọc ID/tên từ dòng SQLite, kiểm tra ID, tên không rỗng/NUL ẩn và giới hạn frame.
     * Bước 2: Cấp phát bản sao tên có NUL kết thúc, điền độ dài và trả Topic thuộc caller.
     */
    out->id = sqlite3_column_int64(stmt, 0);
    const char *name = (const char *)sqlite3_column_text(stmt, 1);
    int bytes = sqlite3_column_bytes(stmt, 1);
    /* Tên chứa NUL hoặc ID sai là dữ liệu lưu trữ lỗi. Tên vượt giới hạn frame cần báo lỗi kích thước riêng. */
    if (!bank_id(out->id) || !name || bytes <= 0 || memchr(name, 0, (size_t)bytes)) return APP_INTERNAL_ERROR;
    if ((size_t)bytes > NQ_MAX_FRAME_BYTES) return APP_PAYLOAD_TOO_LARGE;
    out->name.data = malloc((size_t)bytes + 1);
    if (!out->name.data) return APP_INTERNAL_ERROR;
    memcpy(out->name.data, name, (size_t)bytes);
    out->name.data[bytes] = 0;
    out->name.length = (size_t)bytes;
    return APP_OK;
}

/**
 * @brief Đọc trang chủ đề admin theo id giảm dần, lấy thêm một dòng để xác định has_more.
 *
 * @par Luồng Client → Server — listBankTopics() → sendBankRequest() → BANK_LIST_TOPICS → handle_bank_list_topics() → service_bank_list_topics() → repo_bank_list_topics_tx()
 *
 * @param[in] db DB trong transaction bên gọi; không tự commit/rollback.
 * @param[in] page Limit 1..100 và offset không âm đã chuẩn hóa.
 * @param[out] out DTO thuộc bên gọi; giải phóng bằng topic_page_free.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD, INVALID_STATE hoặc lỗi DB/bộ nhớ.
 */
AppErrorCode repo_bank_list_topics_tx(sqlite3 *db, const Pagination *page, TopicPage *out, AppError *error)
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
        /* Nếu đọc dở một chủ đề, mục đó chưa nằm trong số phần tử hoàn chỉnh mà hàm dọn trang sẽ duyệt. */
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

/**
 * @brief INSERT/UPDATE có RETURNING; mọi thay đổi vẫn thuộc transaction bên gọi.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] input Chuỗi mượn gồm địa chỉ và số byte nội dung do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
static AppErrorCode topic_write(sqlite3 *db, int64_t id, StringView input, Topic *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || (id && !bank_id(id))) return bank_error(error, APP_INVALID_PAYLOAD);
    StringView name = {0};
    AppErrorCode code = bank_name_normalize(input, &name);
    /* Không ghi vào DB khi chuẩn hóa tên thất bại, kể cả trường hợp chỉ có khoảng trắng. */
    if (code != APP_OK) return bank_error(error, code);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, id ? "UPDATE topics SET name=?1 WHERE id=?2 RETURNING id,name"
        : "INSERT INTO topics(name) VALUES(?1) RETURNING id,name", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. Đưa cả địa chỉ và
     * số byte nội dung vào SQLite; cờ cuối chỉ cho biết cách mã hóa chuỗi.
     */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text64(stmt, 1, name.data, name.length, SQLITE_TRANSIENT, SQLITE_UTF8);
    if (rc == SQLITE_OK && id) rc = sqlite3_bind_int64(stmt, 2, id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    Topic result = {0};
    /* Câu lệnh kết thúc mà không trả bản ghi thì dữ liệu yêu cầu không hợp lệ. Các lỗi SQLite khác được chuyển riêng. */
    if (rc == SQLITE_ROW) {
        code = read_topic(stmt, &result);
        if (code == APP_OK) code = db_result(db, sqlite3_step(stmt), true);
    } else code = rc == SQLITE_DONE ? APP_INVALID_PAYLOAD : db_result(db, rc, true);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) *out = result;
    else topic_free(&result);
    return bank_error(error, code);
}

/**
 * @brief Trim tên UTF-8, thêm chủ đề và đọc lại id/name bằng statement có bind.
 *
 * @par Phạm vi sử dụng
 * Được gọi trực tiếp trong server/tests/bank_catalog_test.c.
 * Giao thức hiện tại chỉ có BANK_LIST_TOPICS để đọc danh sách chủ đề trong kho.
 *
 * @param[in] db DB trong transaction ghi bên gọi.
 * @param[in] name Chuỗi mượn; không đổi hoa/thường hoặc khoảng trắng giữa tên.
 * @param[out] out Topic độc lập; bên gọi dùng topic_free, vẫn cần commit transaction.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK; INVALID_PAYLOAD khi tên rỗng/sai/trùng; hoặc lỗi DB/trạng thái.
 */
AppErrorCode repo_bank_create_topic_tx(sqlite3 *db, StringView name, Topic *out, AppError *error)
{
    /*
     * Bước 1: Chọn nhánh tạo chủ đề bằng ID=0 cho topic_write.
     * Bước 2: Chuyển tên và đầu ra cho helper ghi trong giao dịch, trả Topic hoặc mã lỗi.
     */
    return topic_write(db, 0, name, out, error);
}

/**
 * @brief Đổi tên chủ đề, giữ nguyên ID và các tham chiếu trong câu hỏi/đề.
 *
 * @par Phạm vi sử dụng
 * Được gọi trực tiếp trong server/tests/bank_catalog_test.c.
 * Giao thức hiện tại chỉ có BANK_LIST_TOPICS để đọc danh sách chủ đề trong kho.
 *
 * @param[in] db DB trong transaction ghi bên gọi.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] name Tên UTF-8 mượn, được trim như khi thêm.
 * @param[out] out Topic thuộc bên gọi; giải phóng bằng topic_free.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, INVALID_PAYLOAD khi ID thiếu/tên sai hoặc trùng, hoặc lỗi DB.
 */
AppErrorCode repo_bank_update_topic_tx(sqlite3 *db, int64_t id, StringView name, Topic *out, AppError *error)
{
    /*
     * Bước 1: Kiểm tra ID chủ đề trong miền hợp lệ.
     * Bước 2: Chuyển ID/tên cho topic_write để cập nhật và đọc lại Topic trong giao dịch.
     */
    if (!bank_id(id)) return bank_error(error, APP_INVALID_PAYLOAD);
    return topic_write(db, id, name, out, error);
}

/**
 * @brief Tra enum từ chuỗi catalog, không chấp nhận chuỗi tùy ý từ DB.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @param[in] names Chuỗi hoặc dãy byte <code>names</code> do bên gọi cung cấp.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int lookup(const char *text, const char *const *names, size_t count)
{
    /*
     * Bước 1: Nếu có chuỗi, duyệt danh sách tên và so sánh nội dung.
     * Bước 2: Trả chỉ số tên khớp, hoặc -1 nếu chuỗi NULL hay không có trong danh sách.
     */
    if (text) for (size_t i = 0; i < count; ++i) if (!strcmp(text, names[i])) return (int)i;
    return -1;
}

/**
 * @brief Dùng bảng tên công khai của models, không phụ thuộc nội bộ bộ ghép đề.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @return Giá trị kiểu <code>QuestionType</code> tương ứng với kết quả xử lý.
 */
static QuestionType type_code(const char *text)
{
    /*
     * Bước 1: Duyệt các QuestionType được hỗ trợ và so sánh tên giao thức với text nếu có.
     * Bước 2: Trả enum khớp hoặc QUESTION_TYPE_NONE khi không nhận diện được.
     */
    if (text) for (QuestionType type = QUESTION_KANJI_READING; type <= QUESTION_LISTENING_INTEGRATED; ++type)
        if (!strcmp(text, question_type_string(type))) return type;
    return QUESTION_TYPE_NONE;
}

/**
 * @brief Đọc quy tắc dạng/cấp từ catalog JLPT, không lọc theo kho câu hỏi sẵn sàng.
 *
 * @par Luồng Client → Server — getBankTypeCatalog() → sendBankRequest() → BANK_GET_TYPE_CATALOG → handle_bank_get_type_catalog() → service_bank_get_type_catalog() → repo_bank_get_type_catalog_tx()
 *
 * @param[in] db DB trong transaction đọc bên gọi.
 * @param[out] out Catalog theo position; levels theo N1..N5; bên gọi dùng
 *   bank_type_catalog_free.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK hoặc lỗi trạng thái/DB/dữ liệu catalog không hợp lệ.
 */
AppErrorCode repo_bank_get_type_catalog_tx(sqlite3 *db, BankTypeCatalog *out, AppError *error)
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
            /* Không ghi quá mảng cố định nếu DB trả nhiều dạng câu hỏi hơn số dạng giao thức hỗ trợ. */
            if (result.count == QUESTION_LISTENING_INTEGRATED) { code = APP_INTERNAL_ERROR; break; }
            result.items[result.count++] = (BankType){.code = type, .category = (Category)category,
                .position = position, .option_count = options, .selection_unit = (SelectionUnit)unit};
        }
        /* Bước 3: tích lũy levels N1..N5 theo thứ tự SQL, tối đa năm cấp. */
        BankType *item = &result.items[result.count - 1];
        if (sqlite3_column_type(stmt, 5) != SQLITE_NULL) {
            int level = lookup((const char *)sqlite3_column_text(stmt, 5), bank_levels + 1, 5) + 1;
            /* Từ chối cấp JLPT lạ hoặc vượt số cấp có thể biểu diễn thay vì cắt bỏ dữ liệu. */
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

/**
 * @brief Ánh xạ summary; cờ readiness NULL chỉ khi không có dòng trong view.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_summary(sqlite3_stmt *stmt, BankGroupSummary *out)
{
    /*
     * Bước 1: Đọc các cột ID, số câu, độ khó nullable và các cờ active/referenced/readiness vào
     * summary.
     * Bước 2: Kiểm tra ID/số câu, miền độ khó và quy tắc question_difficulty chỉ có cho nhóm một câu;
     * lỗi DB trả lỗi nội bộ.
     */
    *out = (BankGroupSummary){.id = sqlite3_column_int64(stmt, 0), .question_count = sqlite3_column_int64(stmt, 1),
        .difficulty = {sqlite3_column_type(stmt, 2) != SQLITE_NULL, sqlite3_column_int64(stmt, 2)},
        .question_difficulty = {sqlite3_column_type(stmt, 7) != SQLITE_NULL, sqlite3_column_int64(stmt, 7)},
        .is_active = sqlite3_column_int(stmt, 3) != 0, .is_referenced = sqlite3_column_int(stmt, 4) != 0,
        .readiness = {.eligible_now = sqlite3_column_int(stmt, 5) != 0,
            .jlpt_options_valid = {sqlite3_column_type(stmt, 6) != SQLITE_NULL, sqlite3_column_int(stmt, 6) != 0}}};
    /* Kiểm tra miền giá trị ngay khi đọc DB để không đẩy một bản tóm tắt sai sang client. */
    if (!bank_id(out->id) || out->question_count < 0 || out->question_count > NQ_MAX_SAFE_INTEGER
        || (out->difficulty.has_value && (out->difficulty.value < 1 || out->difficulty.value > 5))
        || (out->question_difficulty.has_value != (out->question_count == 1))
        || (out->question_difficulty.has_value && (out->question_difficulty.value < 1 || out->question_difficulty.value > 5))) return APP_INTERNAL_ERROR;
    return APP_OK;
}

/**
 * @brief Đọc summary sau cập nhật trong cùng snapshot; không tải document hoặc giới hạn frame
 *   chi tiết.
 *
 * @par Luồng Client → Server — setBankGroupActive() → sendBankRequest() → BANK_SET_GROUP_ACTIVE → handle_bank_set_group_active() → service_bank_set_group_active() → repo_bank_set_group_active_tx() → repo_bank_get_group_summary_tx() → repo_bank_get_group_readiness_tx()
 *
 * Khi bật nhóm, service còn gọi repo_bank_group_public_fits_tx() để kiểm tra kích thước.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_QUESTION_NOT_FOUND khi
 *   không tìm thấy câu trong đề; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_bank_get_group_summary_tx(sqlite3 *db, int64_t id, BankGroupSummary *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || !bank_id(id)) return bank_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT g.id,(SELECT count(*) FROM questions q WHERE q.group_id=g.id),"
        "g.difficulty,g.is_active,EXISTS(SELECT 1 FROM exam_groups e WHERE e.group_id=g.id UNION ALL SELECT 1 FROM room_attempt_groups a WHERE a.group_id=g.id),"
        "0,NULL,CASE WHEN (SELECT count(*) FROM questions q WHERE q.group_id=g.id)=1 "
        "THEN (SELECT q.difficulty FROM questions q WHERE q.group_id=g.id LIMIT 1) END "
        "FROM question_groups g WHERE g.id=?1", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    BankGroupSummary result = {0};
    AppErrorCode code = rc == SQLITE_ROW ? read_summary(stmt, &result)
        : rc == SQLITE_DONE ? APP_QUESTION_NOT_FOUND : db_result(db, rc, false);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    if (code == APP_OK) code = repo_bank_get_group_readiness_tx(db, id, &result.readiness, error);
    if (code == APP_OK) *out = result;
    return bank_error(error, code);
}

/**
 * @brief Kiểm tra nhóm vừa một response phần thi; chỉ gọi sau khi nhóm đã có trong
 *   bank_ready_groups.
 *
 * @par Luồng Client → Server — setBankGroupActive() → sendBankRequest() → BANK_SET_GROUP_ACTIVE → handle_bank_set_group_active() → service_bank_set_group_active() → repo_bank_set_group_active_tx() → repo_bank_get_group_summary_tx() → repo_bank_get_group_readiness_tx()
 *
 * Khi bật nhóm, service còn gọi repo_bank_group_public_fits_tx() để kiểm tra kích thước.
 *
 * @param[in] db Transaction bên gọi, không tự commit/rollback. @param id Nhóm đang bật và sẵn
 *   sàng.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] error Lỗi tĩnh, có thể NULL.
 * @return APP_OK, PAYLOAD_TOO_LARGE hoặc lỗi DB/nội bộ; không áp trần response chi tiết
 *   admin.
 */
AppErrorCode repo_bank_group_public_fits_tx(sqlite3 *db, int64_t id, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!bank_id(id)) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: mượn snapshot chuẩn từ cùng view mà bộ ghép sử dụng, giữ statement đến hết phép đo. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT payload_json FROM bank_group_payloads WHERE group_id=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = APP_INTERNAL_ERROR;
    if (rc == SQLITE_ROW) {
        const char *snapshot = (const char *)sqlite3_column_text(stmt, 0);
        int bytes = sqlite3_column_bytes(stmt, 0);
        /* Bước 2: dự phòng miền số V1 và tên phần dài nhất; helper loại transcript/đáp án/storage_key. */
        const Section section = {NQ_MAX_SAFE_INTEGER, SECTION_KNOWLEDGE_READING,
                                 NQ_MAX_SAFE_INTEGER, NQ_MAX_SAFE_INTEGER};
        if (snapshot && bytes > 0) {
            code = exam_plan_group_fits((StringView){snapshot, (size_t)bytes}, NQ_MAX_SAFE_INTEGER, &section);
            /* Snapshot do DB dựng: parse lỗi (kể cả thiếu bộ nhớ) là lỗi nội bộ, không phải input client. */
            if (code == APP_INVALID_PAYLOAD) code = APP_INTERNAL_ERROR;
        }
    } else if (rc != SQLITE_DONE) code = db_result(db, rc, false);
    sqlite3_finalize(stmt);
    return bank_error(error, code);
}

/**
 * @brief Cập nhật riêng cờ nhóm, không đổi nội dung/cờ câu; bên gọi kiểm tra readiness và
 *   commit/rollback.
 *
 * @par Luồng Client → Server — setBankGroupActive() → sendBankRequest() → BANK_SET_GROUP_ACTIVE → handle_bank_set_group_active() → service_bank_set_group_active() → repo_bank_set_group_active_tx() → repo_bank_get_group_summary_tx() → repo_bank_get_group_readiness_tx()
 *
 * Khi bật nhóm, service còn gọi repo_bank_group_public_fits_tx() để kiểm tra kích thước.
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] active Giá trị đang hoạt động do bên gọi truyền vào.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_QUESTION_NOT_FOUND khi
 *   không tìm thấy câu trong đề; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode repo_bank_set_group_active_tx(sqlite3 *db, int64_t id, bool active, AppError *error)
{
    /*
     * Bước 1: Kiểm tra giao dịch đang mở và ID nhóm hợp lệ.
     * Bước 2: Prepare UPDATE, bind ID/cờ active, step và ánh xạ lỗi DB.
     * Bước 3: Nếu không dòng nào được cập nhật, trả APP_QUESTION_NOT_FOUND; luôn finalize statement.
     */
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!bank_id(id)) return bank_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "UPDATE question_groups SET is_active=?2 WHERE id=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 2, active);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = db_result(db, rc, false);
    /* UPDATE không chạm dòng nào thì nhóm đã không còn tồn tại, không báo đổi trạng thái thành công. */
    if (code == APP_OK && sqlite3_changes(db) == 0) code = APP_QUESTION_NOT_FOUND;
    sqlite3_finalize(stmt);
    return bank_error(error, code);
}

/**
 * @brief Kiểm tra topic trong snapshot bên gọi, sau quyền admin của service; thiếu không phải
 *   trang rỗng.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] topic Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode filter_topic_exists(sqlite3 *db, NullableInt topic)
{
    /*
     * Bước 1: Nếu không lọc theo topic thì trả APP_OK ngay.
     * Bước 2: Nếu có ID, SELECT kiểm tra tồn tại; không có topic trả lỗi payload, lỗi DB được giữ
     * riêng; finalize trước khi trả.
     */
    if (!topic.has_value) return APP_OK;
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT 1 FROM topics WHERE id=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, topic.value);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    /* Có bộ lọc nhưng chủ đề không tồn tại thì trả lỗi đầu vào, không coi là một trang rỗng. */
    AppErrorCode code = rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_INVALID_PAYLOAD : db_result(db, rc, false);
    sqlite3_finalize(stmt);
    return code;
}

/**
 * @brief Đọc trang nhóm admin theo ID giảm dần, kể cả nhóm tắt hoặc chưa sẵn sàng.
 *
 * @par Luồng Client → Server — listBankGroups() → sendBankRequest() → BANK_LIST_GROUPS → handle_bank_list_groups() → service_bank_list_groups() → repo_bank_list_groups_tx() → repo_bank_get_group_readiness_tx()
 *
 * @param[in] db Transaction đọc của bên gọi. @param filter Filter đã có pagination 1..100.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @param[out] out Trang thuộc bên gọi; dùng bank_group_page_free. @param error Lỗi tĩnh.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK; INVALID_PAYLOAD nếu topic_id không tồn tại; hoặc lỗi nhập/trạng thái/DB.
 *   Filter cấp câu khớp cùng một câu; topic hợp lệ không có nhóm vẫn trả trang rỗng.
 */
AppErrorCode repo_bank_list_groups_tx(sqlite3 *db, const BankFilter *filter, BankGroupPage *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || bank_filter_validate(filter) != APP_OK) return bank_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = filter_topic_exists(db, filter->topic_id);
    /* Dừng trước truy vấn danh sách nếu không xác minh được chủ đề lọc. */
    if (code != APP_OK) return bank_error(error, code);
    /* Bước 1: mọi bộ lọc cấp câu phải khớp cùng một câu; omit vẫn cho phép nhóm rỗng. */
    const char *query =
        "SELECT g.id,(SELECT count(*) FROM questions q WHERE q.group_id=g.id),g.difficulty,g.is_active,"
        "EXISTS(SELECT 1 FROM exam_groups e WHERE e.group_id=g.id UNION ALL SELECT 1 FROM room_attempt_groups a WHERE a.group_id=g.id),0,NULL,"
        "CASE WHEN (SELECT count(*) FROM questions q WHERE q.group_id=g.id)=1 "
        "THEN (SELECT q.difficulty FROM questions q WHERE q.group_id=g.id LIMIT 1) END "
        "FROM question_groups g "
        "WHERE (?1 IS NULL OR g.is_active=?1) AND (?2=0 OR g.difficulty IS ?3) "
        "AND (?4=0 OR EXISTS(SELECT 1 FROM questions q WHERE q.group_id=g.id "
        "AND (?5 IS NULL OR q.topic_id=?5) AND (?6=0 OR q.jlpt_level IS ?7) "
        "AND (?8=0 OR q.question_type IS ?9) AND (?10 IS NULL OR q.difficulty=?10))) "
        /* Phân loại theo nhóm trước LIMIT, tách khỏi điều kiện EXISTS ở cấp câu phía trên.
         * Danh mục quy định đơn vị chọn. Nội dung tùy chỉnh có một câu nhưng có ngữ liệu chung vẫn là nhóm. */
        "AND (?13=0 OR CASE WHEN (SELECT count(*) FROM questions q WHERE q.group_id=g.id)<>1 THEN 2 "
        "ELSE coalesce((SELECT CASE WHEN q.question_type IS NULL AND q.jlpt_level IS NULL "
        "THEN CASE WHEN EXISTS(SELECT 1 FROM stimuli s WHERE s.group_id=g.id) THEN 2 ELSE 1 END "
        "WHEN EXISTS(SELECT 1 FROM jlpt_level_question_types l WHERE l.question_type=q.question_type AND l.jlpt_level=q.jlpt_level) "
        "THEN CASE t.selection_unit WHEN 'question' THEN 1 WHEN 'group' THEN 2 ELSE 0 END ELSE 0 END "
        "FROM questions q LEFT JOIN jlpt_question_types t ON t.code=q.question_type WHERE q.group_id=g.id LIMIT 1),0) END=?13) "
        "ORDER BY g.id DESC LIMIT ?11 OFFSET ?12";
    BankGroupPage result = {.page = filter->page, .items = calloc((size_t)filter->page.limit, sizeof *result.items)};
    sqlite3_stmt *stmt = NULL;
    int rc = result.items ? sqlite3_prepare_v2(db, query, -1, &stmt, NULL) : SQLITE_NOMEM;
    if (rc == SQLITE_OK) rc = filter->is_active.has_value ? sqlite3_bind_int(stmt, 1, filter->is_active.value) : sqlite3_bind_null(stmt, 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 2, filter->has_group_difficulty);
    if (rc == SQLITE_OK) rc = filter->group_difficulty.has_value ? sqlite3_bind_int64(stmt, 3, filter->group_difficulty.value) : sqlite3_bind_null(stmt, 3);
    const bool question_filter = filter->topic_id.has_value || filter->has_jlpt_level
        || filter->has_question_type || filter->question_difficulty.has_value;
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 4, question_filter);
    if (rc == SQLITE_OK) rc = filter->topic_id.has_value ? sqlite3_bind_int64(stmt, 5, filter->topic_id.value) : sqlite3_bind_null(stmt, 5);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 6, filter->has_jlpt_level);
    if (rc == SQLITE_OK) rc = filter->has_jlpt_level && filter->jlpt_level != LEVEL_NONE
        ? sqlite3_bind_text(stmt, 7, bank_levels[filter->jlpt_level], -1, SQLITE_STATIC) : sqlite3_bind_null(stmt, 7);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 8, filter->has_question_type);
    if (rc == SQLITE_OK) rc = filter->has_question_type && filter->question_type != QUESTION_TYPE_NONE
        ? sqlite3_bind_text(stmt, 9, question_type_string(filter->question_type), -1, SQLITE_STATIC) : sqlite3_bind_null(stmt, 9);
    if (rc == SQLITE_OK) rc = filter->question_difficulty.has_value ? sqlite3_bind_int64(stmt, 10, filter->question_difficulty.value) : sqlite3_bind_null(stmt, 10);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 11, filter->page.limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 12, filter->page.offset);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 13, filter->entry_kind);
    code = db_result(db, rc, false);
    /* Bước 2: lấy limit+1 nhưng chỉ sở hữu tối đa limit summary. */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (result.count == (size_t)filter->page.limit) { result.has_more = true; rc = SQLITE_DONE; break; }
        code = read_summary(stmt, &result.items[result.count]);
        /* Chỉ tính readiness cho nhóm trong trang, bind ID hằng để SQLite đẩy lọc vào view.
         * JOIN/correlated outer ID khiến view bị materialize cho toàn bộ kho trước LIMIT. */
        if (code == APP_OK) code = repo_bank_get_group_readiness_tx(db, result.items[result.count].id,
            &result.items[result.count].readiness, error);
        if (code == APP_OK) ++result.count;
    }
    if (code == APP_OK) code = db_result(db, rc, false);
    sqlite3_finalize(stmt);
    /* Lỗi giữa vòng đọc phải loại toàn bộ trang để không làm sai số lượng khi phân trang. */
    if (code == APP_OK) *out = result;
    else bank_group_page_free(&result);
    return bank_error(error, code);
}

/**
 * @brief Hai phép đọc metadata cùng dùng transaction bên gọi, kể cả với đề chưa bắt đầu.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] referenced Giá trị <code>referenced</code> do bên gọi truyền vào.
 * @param[out] out_reference Ô của bên gọi nhận <code>reference</code> từ thao tác này.
 * @param[out] out_ready Ô của bên gọi nhận <code>ready</code> từ thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_QUESTION_NOT_FOUND khi
 *   không tìm thấy câu trong đề; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode group_status(sqlite3 *db, int64_t id, bool referenced, bool *out_reference,
                                BankReadiness *out_ready, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!bank_id(id) || (referenced ? !out_reference : !out_ready)) return bank_error(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db, referenced
        ? "SELECT EXISTS(SELECT 1 FROM exam_groups e WHERE e.group_id=g.id UNION ALL SELECT 1 FROM room_attempt_groups a WHERE a.group_id=g.id) FROM question_groups g WHERE g.id=?1"
        : "SELECT (SELECT b.jlpt_options_valid FROM bank_ready_groups b WHERE b.group_id=?1) "
          "FROM question_groups g WHERE g.id=?1", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_QUESTION_NOT_FOUND : db_result(db, rc, false);
    if (code == APP_OK) {
        if (referenced) *out_reference = sqlite3_column_int(stmt, 0) != 0;
        /* View trả về giá trị đúng hoặc sai cho mỗi nhóm đủ điều kiện, và SQL NULL nếu không có dòng.
         * Một lần đọc lấy được cả hai trường trạng thái, tránh lặp bước kiểm tra tài liệu của câu có dấu sao. */
        else *out_ready = (BankReadiness){.eligible_now = sqlite3_column_type(stmt, 0) != SQLITE_NULL,
            .jlpt_options_valid = {sqlite3_column_type(stmt, 0) != SQLITE_NULL, sqlite3_column_int(stmt, 0) != 0}};
    }
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return bank_error(error, code);
}

/**
 * @brief Kiểm tra mọi exam_groups, bao gồm đề đang chờ; không thay snapshot hoặc nội dung.
 *
 * @par Luồng Client → Server — getBankGroup() → sendBankRequest() → BANK_GET_GROUP → handle_bank_get_group() → service_bank_get_group() → repo_bank_get_group_tx() → repo_bank_group_is_referenced_tx() → repo_bank_get_group_readiness_tx()
 *
 * BANK_UPDATE_GROUP dùng kết quả này để chọn sửa tại chỗ hoặc tạo phiên bản mới.
 *
 * @param[in] db Transaction bên gọi. @param group_id ID nhóm cần tồn tại.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Cờ tham chiếu. @param error Lỗi tĩnh.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK, QUESTION_NOT_FOUND hoặc lỗi nhập/trạng thái/DB.
 */
AppErrorCode repo_bank_group_is_referenced_tx(sqlite3 *db, int64_t id, bool *out, AppError *error)
{
    /*
     * Bước 1: Chọn nhánh kiểm tra tham chiếu của group_status bằng cờ true.
     * Bước 2: Truyền out cho kết quả referenced và trả mã helper trong giao dịch hiện tại.
     */
    return group_status(db, id, true, out, NULL, error);
}

/**
 * @brief Đọc readiness từ view; không có dòng trả false/null, không tự kiểm tra quy tắc ghép.
 *
 * @par Luồng Client → Server — listBankGroups() → sendBankRequest() → BANK_LIST_GROUPS → handle_bank_list_groups() → service_bank_list_groups() → repo_bank_list_groups_tx() → repo_bank_get_group_readiness_tx()
 *
 * Chi tiết và tóm tắt nhóm cũng dùng hàm này để kiểm tra điều kiện sử dụng.
 *
 * @param[in] db Transaction bên gọi. @param group_id ID nhóm cần tồn tại.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out eligible_now và jlpt_options_valid nullable. @param error Lỗi tĩnh.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK, QUESTION_NOT_FOUND hoặc lỗi nhập/trạng thái/DB.
 */
AppErrorCode repo_bank_get_group_readiness_tx(sqlite3 *db, int64_t id, BankReadiness *out, AppError *error)
{
    /*
     * Bước 1: Chọn nhánh đọc readiness của group_status bằng cờ false.
     * Bước 2: Truyền out cho kết quả readiness và trả mã helper trong giao dịch hiện tại.
     */
    return group_status(db, id, false, NULL, out, error);
}

/**
 * @brief Chỉ cộng cận dưới của wire; không dùng dự trù envelope để từ chối nhầm nhóm vừa
 *   trần.
 * @param[in] used Giá trị <code>used</code> do bên gọi truyền vào.
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @return APP_OK khi bước xử lý thành công; APP_PAYLOAD_TOO_LARGE khi dữ liệu vượt giới hạn;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_budget(size_t *used, size_t bytes)
{
    /*
     * Bước 1: So sánh số byte sắp đọc với phần ngân sách frame còn lại.
     * Bước 2: Nếu vừa ngân sách thì tăng used; nếu vượt trả APP_PAYLOAD_TOO_LARGE và giữ nguyên used.
     */
    /* So sánh với dung lượng còn lại trước khi cộng để tránh tràn số và vượt ngân sách frame. */
    if (bytes > NQ_MAX_FRAME_BYTES - *used) return APP_PAYLOAD_TOO_LARGE;
    *used += bytes;
    return APP_OK;
}

/**
 * @brief Sao chép text SQLite, phân biệt SQL NULL với chuỗi rỗng và từ chối NUL/UTF-8 lỗi.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[in] nullable Giá trị có thể không có do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận chuỗi có vùng nhớ riêng và độ dài nội dung khi thao tác
 *   có kết quả.
 * @param[in] used Giá trị <code>used</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode copy_column(sqlite3_stmt *stmt, int column, bool nullable, OwnedString *out, size_t *used)
{
    /*
     * Bước 1: Xử lý SQL NULL theo cờ nullable, kiểm tra chuỗi không chứa NUL ẩn.
     * Bước 2: Trừ ngân sách byte và tạo thử JSON string để xác nhận văn bản hợp lệ.
     * Bước 3: Cấp phát bản sao có NUL kết thúc, chỉ ghi OwnedString khi cấp phát thành công.
     */
    /* Chỉ chấp nhận NULL với cột tùy chọn, không đổi trường bắt buộc bị thiếu thành chuỗi rỗng. */
    if (sqlite3_column_type(stmt, column) == SQLITE_NULL) return nullable ? APP_OK : APP_INTERNAL_ERROR;
    const char *text = (const char *)sqlite3_column_text(stmt, column);
    size_t length = (size_t)sqlite3_column_bytes(stmt, column);
    if (!text || memchr(text, 0, length)) return APP_INTERNAL_ERROR;
    AppErrorCode code = read_budget(used, length);
    if (code != APP_OK) return code;
    json_t *probe = json_stringn(text, length);
    /* Không vượt qua kiểm tra chuỗi JSON thì dừng trước khi sao chép dữ liệu ra ngoài. */
    if (!probe) return APP_INTERNAL_ERROR;
    json_decref(probe);
    char *copy = malloc(length + 1);
    if (!copy) return APP_INTERNAL_ERROR;
    memcpy(copy, text, length); copy[length] = 0;
    *out = (OwnedString){copy, length};
    return APP_OK;
}

/**
 * @brief Chuẩn hóa JSON lưu trong DB; khoảng trắng import không làm sai giới hạn wire.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] column Chỉ số cột cần lấy từ dòng SQLite đang đứng.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in] used Giá trị <code>used</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode copy_document(sqlite3_stmt *stmt, int column, ContentDocument *out, size_t *used)
{
    /*
     * Bước 1: Parse cột JSON theo đúng số byte, cấm khóa trùng và yêu cầu object chứa mảng blocks.
     * Bước 2: Đo dạng compact, kiểm tra ngân sách rồi cấp phát buffer và serialize tài liệu.
     * Bước 3: Dọn cây JSON; thành công bàn giao document kết thúc NUL, lỗi thì free buffer tạm.
     */
    const char *text = (const char *)sqlite3_column_text(stmt, column);
    size_t length = (size_t)sqlite3_column_bytes(stmt, column);
    json_error_t error;
    /* Đưa số byte nội dung cho Jansson; dữ liệu JSON đọc từ mạng có thể không có ký tự kết thúc
     * chuỗi.
     */
    json_t *document = text ? json_loadb(text, length, JSON_REJECT_DUPLICATES, &error) : NULL;
    /* JSON lưu trong kho không phân tích được là lỗi nội bộ, không phải lỗi yêu cầu đọc của admin. */
    if (!document) return APP_INTERNAL_ERROR;
    AppErrorCode code = json_is_object(document) && json_is_array(json_object_get(document, "blocks")) ? APP_OK : APP_INTERNAL_ERROR;
    size_t compact = code == APP_OK ? json_dumpb(document, NULL, 0, JSON_COMPACT) : 0;
    if (code == APP_OK) code = compact ? read_budget(used, compact) : APP_INTERNAL_ERROR;
    char *copy = code == APP_OK ? malloc(compact + 1) : NULL;
    if (code == APP_OK && !copy) code = APP_INTERNAL_ERROR;
    /* Nếu lần ghi JSON không khớp kích thước đã đo, không bàn giao vùng nhớ có nội dung dở. */
    if (code == APP_OK && json_dumpb(document, copy, compact, JSON_COMPACT) != compact) code = APP_INTERNAL_ERROR;
    json_decref(document);
    if (code == APP_OK) { copy[compact] = 0; out->json = (OwnedString){copy, compact}; }
    else free(copy);
    return code;
}

/**
 * @brief Tăng mảng theo cấp số nhân; phần tử mới luôn zero để free an toàn khi đọc lỗi.
 * @param[in] items Giá trị <code>items</code> do bên gọi truyền vào.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @param[out] capacity Sức chứa tối đa mà lượt này được phép dùng.
 * @param[in] item_size Giá trị <code>item</code> kích thước do bên gọi truyền vào.
 * @return Con trỏ đến vùng nhớ mới khi cấp phát được; NULL nếu không tạo được kết quả.
 */
static void *grow_items(void *items, size_t count, size_t *capacity, size_t item_size)
{
    /*
     * Bước 1: Trả mảng cũ nếu count còn nhỏ hơn capacity; nếu đầy, chọn gấp đôi dung lượng hoặc bắt
     * đầu từ 4.
     * Bước 2: Kiểm tra tràn phép nhân và realloc bằng biến tạm; lỗi thì trả NULL.
     * Bước 3: Điền 0 phần dung lượng mới, cập nhật capacity và trả con trỏ mở rộng.
     */
    if (count < *capacity) return items;
    size_t next = *capacity ? *capacity * 2 : 4;
    /* Kiểm tra giới hạn số byte trước khi nhân. Nếu realloc lỗi, vùng nhớ cũ vẫn thuộc bên gọi. */
    if (next > SIZE_MAX / item_size) return NULL;
    void *expanded = realloc(items, next * item_size);
    if (!expanded) return NULL;
    memset((unsigned char *)expanded + *capacity * item_size, 0, (next - *capacity) * item_size);
    *capacity = next;
    return expanded;
}

/**
 * @brief Đọc stimuli trực tiếp theo position; không phụ thuộc readiness của nhóm.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in,out] group Giá trị nhóm câu hỏi của bên gọi, được cập nhật trong lượt này.
 * @param[in] used Giá trị <code>used</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode load_stimuli(sqlite3 *db, int64_t id, BankGroupDetail *group, size_t *used)
{
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp. Độ dài SQL là -1 để SQLite đọc tới dấu kết thúc chuỗi. Hàm ghi câu
     * lệnh đã chuẩn bị vào biến con trỏ phía gọi.
     */
    int rc = sqlite3_prepare_v2(db, "SELECT position,label,content_json FROM stimuli WHERE group_id=?1 ORDER BY position", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    AppErrorCode code = db_result(db, rc, false);
    size_t capacity = 0;
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        code = read_budget(used, 16);
        if (code != APP_OK) break;
        void *items = grow_items(group->stimuli, group->stimulus_count, &capacity, sizeof *group->stimuli);
        if (!items) { code = APP_INTERNAL_ERROR; break; }
        group->stimuli = items;
        Stimulus *item = &group->stimuli[group->stimulus_count++];
        item->position = sqlite3_column_int64(stmt, 0);
        if (!bank_id(item->position)) { code = APP_INTERNAL_ERROR; break; }
        code = copy_column(stmt, 1, true, &item->label, used);
        if (code == APP_OK) code = copy_document(stmt, 2, &item->content, used);
    }
    if (code == APP_OK) code = db_result(db, rc, false);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return code;
}

/**
 * @brief Đọc metadata câu một lần; giữ cả câu tắt và mức độ khó riêng của câu.
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in] used Giá trị <code>used</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode read_question(sqlite3_stmt *stmt, BankQuestion *out, size_t *used)
{
    /*
     * Bước 1: Đọc ID, vị trí, chủ đề, độ khó, đáp án đúng và cờ active; kiểm tra các miền bắt buộc.
     * Bước 2: Ánh xạ JLPT/question_type và yêu cầu cả hai cùng có hoặc cùng không có theo dữ liệu DB.
     * Bước 3: Sao chép prompt document và target_ref_id nullable, cùng theo ngân sách byte của nhóm.
     */
    out->id = sqlite3_column_int64(stmt, 0); out->position = sqlite3_column_int64(stmt, 1);
    out->topic_id = sqlite3_column_int64(stmt, 2); out->difficulty = sqlite3_column_int64(stmt, 5);
    out->correct_option_position = sqlite3_column_int64(stmt, 8); out->is_active = sqlite3_column_int(stmt, 9) != 0;
    /* Không cho ID hoặc vị trí sai miền đi tiếp tới bước ghép câu hỏi với các lựa chọn. */
    if (!bank_id(out->id) || !bank_id(out->position) || !bank_id(out->topic_id)
        || !bank_id(out->correct_option_position) || out->difficulty < 1 || out->difficulty > 5) return APP_INTERNAL_ERROR;
    if (sqlite3_column_type(stmt, 3) != SQLITE_NULL) {
        int level = lookup((const char *)sqlite3_column_text(stmt, 3), bank_levels + 1, 5) + 1;
        out->jlpt_level = (JlptLevel)level;
        out->question_type = type_code((const char *)sqlite3_column_text(stmt, 4));
        /* Cấp JLPT và dạng câu phải đi cùng nhau. Không suy đoán giá trị còn thiếu từ cột kia. */
        if (!level || out->question_type == QUESTION_TYPE_NONE) return APP_INTERNAL_ERROR;
    } else if (sqlite3_column_type(stmt, 4) != SQLITE_NULL) return APP_INTERNAL_ERROR;
    AppErrorCode code = copy_document(stmt, 6, &out->prompt, used);
    if (code == APP_OK) code = copy_column(stmt, 7, true, &out->target_ref_id, used);
    return code;
}

/**
 * @brief Một JOIN lấy toàn bộ câu/options; thứ tự q.position/o.position không phụ thuộc ID.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in,out] group Giá trị nhóm câu hỏi của bên gọi, được cập nhật trong lượt này.
 * @param[in] used Giá trị <code>used</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode load_questions(sqlite3 *db, int64_t id, BankGroupDetail *group, size_t *used)
{
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db,
        "SELECT q.id,q.position,q.topic_id,q.jlpt_level,q.question_type,q.difficulty,q.prompt_json,q.target_ref_id,"
        "q.correct_option_position,q.is_active,o.position,o.presentation,o.content_json FROM questions q "
        "LEFT JOIN question_options o ON o.question_id=q.id WHERE q.group_id=?1 ORDER BY q.position,o.position", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    AppErrorCode code = db_result(db, rc, false);
    size_t capacity = 0, option_capacity = 0;
    BankQuestion *question = NULL;
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (!question || question->id != sqlite3_column_int64(stmt, 0)) {
            code = read_budget(used, 64);
            if (code != APP_OK) break;
            void *items = grow_items(group->questions, group->question_count, &capacity, sizeof *group->questions);
            if (!items) { code = APP_INTERNAL_ERROR; break; }
            group->questions = items;
            question = &group->questions[group->question_count++]; option_capacity = 0;
            code = read_question(stmt, question, used);
        }
        if (code != APP_OK || sqlite3_column_type(stmt, 10) == SQLITE_NULL) continue;
        code = read_budget(used, 16);
        if (code != APP_OK) break;
        void *items = grow_items(question->options, question->option_count, &option_capacity, sizeof *question->options);
        if (!items) { code = APP_INTERNAL_ERROR; break; }
        question->options = items;
        QuestionOption *option = &question->options[question->option_count++];
        option->position = sqlite3_column_int64(stmt, 10);
        int presentation = lookup((const char *)sqlite3_column_text(stmt, 11), (const char *const[]){"content", "number_only"}, 2);
        if (!bank_id(option->position) || presentation < 0) { code = APP_INTERNAL_ERROR; break; }
        option->presentation = (OptionPresentation)presentation;
        if (option->presentation == OPTION_CONTENT) code = copy_document(stmt, 12, &option->content, used);
        else if (sqlite3_column_type(stmt, 12) != SQLITE_NULL) code = APP_INTERNAL_ERROR;
    }
    if (code == APP_OK) code = db_result(db, rc, false);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return code;
}

/**
 * @brief Chỉ đọc metadata phiên bản media được nhắc trong document, không đọc byte/đường dẫn
 *   tệp.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in,out] group Giá trị nhóm câu hỏi của bên gọi, được cập nhật trong lượt này.
 * @param[in] used Giá trị <code>used</code> do bên gọi truyền vào.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode load_assets(sqlite3 *db, int64_t id, BankGroupDetail *group, size_t *used)
{
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(db,
        "SELECT id,kind,media_type,sha256,byte_size FROM assets WHERE id IN "
        "(SELECT asset_id FROM bank_group_nodes WHERE group_id=?1 AND node_type IN ('image','audio')) ORDER BY id", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    AppErrorCode code = db_result(db, rc, false);
    size_t capacity = 0;
    /* Bước 3: Chạy câu lệnh đã gắn tham số. SQLITE_ROW báo có một dòng kết quả, SQLITE_DONE báo
     * câu lệnh đã chạy xong.
     */
    while (code == APP_OK && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        code = read_budget(used, 64);
        if (code != APP_OK) break;
        void *items = grow_items(group->assets, group->asset_count, &capacity, sizeof *group->assets);
        if (!items) { code = APP_INTERNAL_ERROR; break; }
        group->assets = items;
        AssetMetadata *asset = &group->assets[group->asset_count++];
        int kind = lookup((const char *)sqlite3_column_text(stmt, 1), (const char *const[]){"image", "audio"}, 2);
        asset->byte_size = sqlite3_column_int64(stmt, 4);
        const char *hash = (const char *)sqlite3_column_text(stmt, 3);
        /* Chỉ sao chép SHA-256 sau khi kiểm tra đủ 64 ký tự hex và loại tệp hợp lệ. */
        if (kind < 0 || !bank_id(asset->byte_size) || !hash || sqlite3_column_bytes(stmt, 3) != 64) { code = APP_INTERNAL_ERROR; break; }
        for (size_t i = 0; i < 64; ++i) if (!((hash[i] >= '0' && hash[i] <= '9') || (hash[i] >= 'a' && hash[i] <= 'f'))) code = APP_INTERNAL_ERROR;
        if (code != APP_OK) break;
        memcpy(asset->sha256, hash, 64); asset->kind = (AssetKind)kind;
        code = read_budget(used, 64);
        if (code == APP_OK) code = copy_column(stmt, 0, false, &asset->id, used);
        if (code == APP_OK) code = copy_column(stmt, 2, false, &asset->media_type, used);
    }
    if (code == APP_OK) code = db_result(db, rc, false);
    /* Bước 4: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    return code;
}

/**
 * @brief Đọc toàn bộ nhóm và con trong snapshot bên gọi; không lấy payload đã lọc của bộ ghép.
 *
 * @par Luồng Client → Server — getBankGroup() → sendBankRequest() → BANK_GET_GROUP → handle_bank_get_group() → service_bank_get_group() → repo_bank_get_group_tx() → repo_bank_group_is_referenced_tx() → repo_bank_get_group_readiness_tx()
 *
 * BANK_CREATE_GROUP và BANK_UPDATE_GROUP cũng đọc lại nhóm trước khi commit.
 *
 * @param[in] db Transaction bên gọi. @param group_id ID nhóm dương trong miền JS an toàn.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[out] out Nhóm sở hữu document/mảng/metadata, dùng bank_group_detail_free. @param
 *   error Lỗi tĩnh.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK, QUESTION_NOT_FOUND, PAYLOAD_TOO_LARGE hoặc lỗi nhập/DB/dữ liệu lưu.
 */
AppErrorCode repo_bank_get_group_tx(sqlite3 *db, int64_t id, BankGroupDetail *out, AppError *error)
{
    if (!bank_tx(db)) return bank_error(error, APP_INVALID_STATE);
    if (!out || !bank_id(id)) return bank_error(error, APP_INVALID_PAYLOAD);
    /* Bước 1: đọc nhóm gốc kể cả tắt/rỗng; không lấy payload đã lọc của bộ ghép đề. */
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT instructions_json,transcript,difficulty,is_active FROM question_groups WHERE id=?1", -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, id);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    AppErrorCode code = rc == SQLITE_ROW ? APP_OK : rc == SQLITE_DONE ? APP_QUESTION_NOT_FOUND : db_result(db, rc, false);
    BankGroupDetail result = {.id = id};
    size_t used = 0;
    if (code == APP_OK) {
        result.difficulty = (NullableInt){sqlite3_column_type(stmt, 2) != SQLITE_NULL, sqlite3_column_int64(stmt, 2)};
        result.is_active = sqlite3_column_int(stmt, 3) != 0;
        if (result.difficulty.has_value && (result.difficulty.value < 1 || result.difficulty.value > 5)) code = APP_INTERNAL_ERROR;
        if (code == APP_OK) code = copy_document(stmt, 0, &result.instructions, &used);
        if (code == APP_OK) code = copy_column(stmt, 1, true, &result.transcript, &used);
    }
    sqlite3_finalize(stmt);
    /* Bước 2: cùng snapshot đọc đầy đủ con, metadata media và trạng thái tham chiếu/readiness. */
    if (code == APP_OK) code = load_stimuli(db, id, &result, &used);
    if (code == APP_OK) code = load_questions(db, id, &result, &used);
    if (code == APP_OK) code = load_assets(db, id, &result, &used);
    if (code == APP_OK) code = repo_bank_group_is_referenced_tx(db, id, &result.is_referenced, error);
    if (code == APP_OK) code = repo_bank_get_group_readiness_tx(db, id, &result.readiness, error);
    /* Bước 3: output sở hữu toàn bộ bộ nhớ; lỗi không trả nhóm đọc dở. */
    /* Dọn cả các thành phần đã đọc trước khi lỗi xảy ra, kể cả lỗi kiểm tra trạng thái cuối cùng. */
    if (code == APP_OK) *out = result;
    else bank_group_detail_free(&result);
    return bank_error(error, code);
}
