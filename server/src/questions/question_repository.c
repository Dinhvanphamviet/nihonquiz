/**
 * @file question_repository.c
 * @author Nguyễn Minh Quân
 * @brief Đọc danh mục, dựng bố cục và truy vấn ứng viên câu đơn từ kho hiện hành.
 *
 * Người phụ trách: Nguyễn Minh Quân.
 * Tổng quan: Danh mục cấu hình, chọn câu đơn và ghép snapshot đề theo quota.
 */

#include "questions_internal.h"
#include "clock.h"
#include "permissions.h"

#include <stdlib.h>
#include <string.h>

const char *const section_codes[] = {
    "custom", "knowledge_reading", "vocabulary", "grammar_reading", "listening"
};
const char *const category_names[] = { "vocabulary", "grammar", "reading", "listening" };

/**
 * @brief Ghi mã kết quả cho bên gọi rồi truyền lại mã đó.
 * @par Luồng gọi
 * page_response() / handle_list_topics() / handle_list_question_types() → questions_result().
 *
 * @param[out] error Ô nhận mã, có thể là NULL khi chỉ cần giá trị trả về.
 * @param[in] code Mã kết quả của bước đọc kho hoặc ghép đề vừa thực hiện.
 * @return Chính code, kể cả khi error là NULL.
 */
AppErrorCode questions_result(AppError *error, AppErrorCode code)
{
    /*
     * Bước 1: Ghi mã code vào AppError qua app_error_set.
     * Bước 2: Trả lại cùng mã để caller dùng thống nhất cả giá trị trả về và chi tiết lỗi.
     */
    app_error_set(error, code);
    return code;
}

/**
 * @brief Đổi trạng thái SQLite sang mã kết quả chung của ứng dụng.
 * @par Luồng gọi
 * check_catalog_entry() / copy_snapshot() / service_exam_plan_build_tx() → questions_db_result().
 *
 * @param[in] rc Mã do lời gọi SQLite trả về.
 * @return APP_OK cho SQLITE_DONE. Các mã khác theo database_sqlite_error_code().
 */
AppErrorCode questions_db_result(int rc)
{
    /*
     * Bước 1: Nhận diện SQLITE_DONE là thao tác SQLite hoàn tất thành công.
     * Bước 2: Các mã còn lại chuyển qua database_sqlite_error_code để dùng mã lỗi ứng dụng.
     */
    return rc == SQLITE_DONE ? APP_OK : database_sqlite_error_code(rc);
}

/**
 * @brief Đổi giá trị enum cấp JLPT sang tên dùng trong phản hồi và truy vấn.
 * @par Luồng gọi
 * service_exam_config_validate_tx() / service_question_type_list_available() / service_exam_sections_build_tx() → jlpt_level_name().
 *
 * @param[in] level Cấp JLPT đã đọc từ cấu hình hoặc dữ liệu DB.
 * @return Chuỗi tĩnh từ N1 đến N5. NULL nếu level nằm ngoài khoảng, chuỗi trả về không cần giải
 *   phóng.
 */
const char *jlpt_level_name(JlptLevel level)
{
    /*
     * Bước 1: Tra enum level trong miền LEVEL_N1..LEVEL_N5.
     * Bước 2: Trả chuỗi tên tĩnh tương ứng, hoặc NULL nếu enum ngoài miền.
     */
    static const char *const names[] = { NULL, "N1", "N2", "N3", "N4", "N5" };
    return level >= LEVEL_N1 && level <= LEVEL_N5 ? names[level] : NULL;
}

/**
 * @brief Tra dữ liệu dùng trong danh mục và bộ ghép đề.
 * @par Luồng gọi
 * service_question_type_list_available() / service_exam_sections_build_tx() → lookup().
 *
 * @param[in] name Tên của đối tượng đang đọc hoặc ghi trong thao tác này.
 * @param[in] values Chuỗi hoặc dãy byte <code>values</code> do bên gọi cung cấp.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int lookup(const char *name, const char *const values[], size_t count)
{
    /*
     * Bước 1: Nếu name khác NULL, duyệt các chuỗi values và so sánh nội dung.
     * Bước 2: Trả chỉ số khớp đầu tiên hoặc -1 khi không tìm thấy.
     */
    if (name != NULL) {
        for (size_t i = 0; i < count; ++i)
            if (strcmp(name, values[i]) == 0) return (int)i;
    }
    return -1;
}

/**
 * @brief Tìm enum tương ứng với tên dạng câu hỏi đọc từ dữ liệu.
 * @param[in] name Tên dạng câu hỏi cần so với danh sách tên đã biết.
 * @return Enum tìm được khi tên khớp. QUESTION_TYPE_NONE nếu name là NULL hoặc không có tên
 *   tương ứng.
 */
static QuestionType question_type(const char *name)
{
    /*
     * Bước 1: Nếu có tên, duyệt enum từ sau QUESTION_TYPE_NONE đến khi question_type_string trả NULL.
     * Bước 2: Trả loại câu có chuỗi khớp, nếu không có thì trả QUESTION_TYPE_NONE.
     */
    if (name != NULL) {
        for (QuestionType type = QUESTION_TYPE_NONE + 1; question_type_string(type); ++type)
            if (strcmp(name, question_type_string(type)) == 0) return type;
    }
    return QUESTION_TYPE_NONE;
}

/**
 * @brief Đọc chuỗi của một cột trong dòng kết quả SQLite hiện tại.
 * @par Luồng gọi
 * service_topic_list() / service_question_type_list_available() / service_exam_sections_build_tx() → column().
 *
 * @param[in] stmt Statement vừa trả SQLITE_ROW, còn giữ dòng cần đọc.
 * @param[in] index Chỉ số cột, đếm từ 0 theo thứ tự SELECT.
 * @return Chuỗi SQLite cho mượn, hoặc NULL nếu giá trị SQL là NULL hay chuyển đổi lỗi. Sao chép
 *   trước khi chạy bước tiếp hoặc giải phóng statement nếu cần dùng lâu hơn.
 */
static const char *column(sqlite3_stmt *stmt, int index)
{
    /*
     * Bước 1: Đọc cột index của dòng statement hiện tại qua sqlite3_column_text.
     * Bước 2: Ép kiểu và trả con trỏ chuỗi mượn, vòng đời vẫn do SQLite quản lý.
     */
    return (const char *)sqlite3_column_text(stmt, index);
}

/**
 * @brief Gắn chủ đề.
 * @par Luồng gọi
 * service_question_type_list_available() / repo_question_candidates_load_tx() → bind_topic().
 *
 * @param[in,out] stmt Statement SQLite do tầng gọi chuẩn bị; trạng thái dòng hiện tại dùng để
 *   đọc cột hoặc chạy truy vấn.
 * @param[in] index Giá trị <code>index</code> do bên gọi truyền vào.
 * @param[in] topic Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return Giá trị số đã tính cho tham số SQL chủ đề.
 */
static int bind_topic(sqlite3_stmt *stmt, int index, NullableInt topic)
{
    /*
     * Bước 1: Kiểm tra cờ has_value của bộ lọc chủ đề.
     * Bước 2: Bind topic.value dạng int64 khi có, nếu không bind SQL NULL, trả mã SQLite.
     */
    return topic.has_value ? sqlite3_bind_int64(stmt, index, topic.value) : sqlite3_bind_null(stmt, index);
}

/**
 * @brief Kiểm tra hợp lệ chủ đề.
 * @par Luồng gọi
 * service_question_type_list_available() → valid_topic().
 *
 * @param[in] topic Giá trị số có cờ cho biết đã được cung cấp hay chưa do bên gọi cung cấp.
 * @return true khi dữ liệu đạt các điều kiện của hàm; false khi có điều kiện không đạt.
 */
static bool valid_topic(NullableInt topic)
{
    /*
     * Bước 1: Chấp nhận bộ lọc không chỉ định topic.
     * Bước 2: Nếu có topic, yêu cầu ID dương và không vượt NQ_MAX_SAFE_INTEGER.
     */
    return !topic.has_value || (topic.value > 0 && topic.value <= NQ_MAX_SAFE_INTEGER);
}

/**
 * @brief Bắt đầu danh mục.
 * @par Luồng gọi
 * service_topic_list() / service_question_type_list_available() → catalog_begin().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   APP_INTERNAL_ERROR khi không hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát
 *   sinh ở đó.
 */
static AppErrorCode catalog_begin(ServiceContext *services, const RequestContext *context, const Pagination *page)
{
    /*
     * Bước 1: Kiểm tra services/context/phân trang và lấy thời gian server hợp lệ.
     * Bước 2: Mở giao dịch đọc rồi xác minh người dùng trong cùng snapshot, dọn User tạm.
     * Bước 3: Rollback nếu xác thực lỗi; khi thành công giữ giao dịch mở cho truy vấn catalog.
     */
    if (!services || !services->db || !context || !page || page->limit < 1 || page->limit > 100 ||
        page->offset < 0 || page->offset > NQ_MAX_SAFE_INTEGER) return APP_INVALID_PAYLOAD;
    int64_t now = clock_unix_seconds();
    if (now < 0) return APP_INTERNAL_ERROR;
    AppErrorCode code = database_begin_read(services->db);
    if (code != APP_OK) return code;
    User user = {0};
    code = require_authenticated_tx(services, context, now, &user, NULL);
    user_free(&user);
    if (code != APP_OK) database_rollback(services->db);
    return code;
}

/**
 * @brief Hoàn tất danh mục.
 * @par Luồng gọi
 * service_topic_list() / service_question_type_list_available() → catalog_finish().
 *
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] code Mã kết quả của bước xử lý trước đó do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode catalog_finish(sqlite3 *db, AppErrorCode code)
{
    /*
     * Bước 1: Commit khi truy vấn catalog thành công.
     * Bước 2: Rollback khi truy vấn hoặc commit lỗi và trả mã cuối cùng.
     */
    if (code == APP_OK) code = database_commit(db);
    if (code != APP_OK) database_rollback(db);
    return code;
}

/**
 * @brief Đọc trang chủ đề cho kết nối có phiên hợp lệ. Caller giải phóng out bằng
 *   topic_page_free.
 * @par Luồng gọi
 * handle_list_topics() → service_topic_list().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] page Giới hạn số dòng và vị trí bắt đầu trang do bên gọi cung cấp.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_topic_list(ServiceContext *services, const RequestContext *context,
                       const Pagination *page, TopicPage *out, AppError *error)
{
    if (!out) return questions_result(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = catalog_begin(services, context, page);
    if (code != APP_OK) return questions_result(error, code);
    TopicPage result = { .page = *page, .items = calloc((size_t)page->limit, sizeof *result.items) };
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = result.items ? sqlite3_prepare_v2(services->db,
        "SELECT id,name FROM topics ORDER BY id LIMIT ?1 OFFSET ?2", -1, &stmt, NULL) : SQLITE_NOMEM;
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 1, page->limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 2, page->offset);
    if (rc == SQLITE_OK) {
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            if (result.count == (size_t)page->limit) { result.has_more = true; rc = SQLITE_DONE; break; }
            const char *name = column(stmt, 1);
            size_t length = (size_t)sqlite3_column_bytes(stmt, 1);
            Topic *item = &result.items[result.count];
            item->id = sqlite3_column_int64(stmt, 0);
            if (!name || item->id < 1 || item->id > NQ_MAX_SAFE_INTEGER) { rc = SQLITE_ERROR; break; }
            item->name.data = malloc(length + 1);
            if (!item->name.data) { rc = SQLITE_NOMEM; break; }
            memcpy(item->name.data, name, length + 1);
            item->name.length = length;
            ++result.count;
        }
    }
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    code = catalog_finish(services->db, questions_db_result(rc));
    if (code == APP_OK) *out = result;
    else topic_page_free(&result);
    return questions_result(error, code);
}

/**
 * @brief Đếm kho sẵn sàng theo cấp, chủ đề và đơn vị chọn của từng dạng.
 * @par Luồng gọi
 * handle_list_question_types() → service_question_type_list_available().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_question_type_list_available(ServiceContext *services, const RequestContext *context,
                                          const CatalogFilter *filter, QuestionTypePage *out, AppError *error)
{
    if (!out || !filter || !jlpt_level_name(filter->jlpt_level) || !valid_topic(filter->topic_id))
        return questions_result(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = catalog_begin(services, context, &filter->page);
    if (code != APP_OK) return questions_result(error, code);
    QuestionTypePage result = { .page = filter->page,
        .items = calloc((size_t)filter->page.limit, sizeof *result.items) };
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = result.items ? sqlite3_prepare_v2(services->db,
        "SELECT question_type,category,selection_unit,count(*),"
        "count(CASE WHEN selection_difficulty=1 THEN 1 END),"
        "count(CASE WHEN selection_difficulty=2 THEN 1 END),"
        "count(CASE WHEN selection_difficulty=3 THEN 1 END),"
        "count(CASE WHEN selection_difficulty=4 THEN 1 END),"
        "count(CASE WHEN selection_difficulty=5 THEN 1 END),"
        "count(*)-count(selection_difficulty) FROM exam_inventory "
        "WHERE jlpt_level=?1 AND (?2 IS NULL OR topic_id=?2) "
        "GROUP BY question_type,category,selection_unit,type_position ORDER BY type_position "
        "LIMIT ?3 OFFSET ?4", -1, &stmt, NULL) : SQLITE_NOMEM;
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, jlpt_level_name(filter->jlpt_level), -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = bind_topic(stmt, 2, filter->topic_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 3, filter->page.limit + 1);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int64(stmt, 4, filter->page.offset);
    if (rc == SQLITE_OK) {
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            if (result.count == (size_t)filter->page.limit) { result.has_more = true; rc = SQLITE_DONE; break; }
            const int category = lookup(column(stmt, 1), category_names, 4);
            AvailableQuestionType item = {
                .question_type = question_type(column(stmt, 0)), .category = (Category)category,
                .selection_unit = UNIT_QUESTION,
                .available_count = sqlite3_column_int64(stmt, 3), .unrated_count = sqlite3_column_int64(stmt, 9)
            };
            if (category < 0 || !item.question_type) { rc = SQLITE_ERROR; break; }
            for (int i = 0; i < 5; ++i) item.level_counts[i] = sqlite3_column_int64(stmt, 4 + i);
            result.items[result.count++] = item;
        }
    }
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    code = catalog_finish(services->db, questions_db_result(rc));
    if (code == APP_OK) *out = result;
    else question_type_page_free(&result);
    return questions_result(error, code);
}

/**
 * @brief Dựng thứ tự phần thi từ cấu hình custom hoặc catalog JLPT trong transaction của
 *   bên gọi.
 * @par Luồng gọi
 * service_exam_config_validate_tx() / service_exam_plan_build_tx() → service_exam_sections_build_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[out] out Ô của bên gọi nhận danh sách phần thi và thời lượng từng phần khi thao tác
 *   có kết quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; APP_INTERNAL_ERROR khi không
 *   hoàn tất được bước nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode service_exam_sections_build_tx(ServiceContext *services, const ExamConfig *config,
                                   SectionList *out, AppError *error)
{
    if (!services || !services->db || sqlite3_get_autocommit(services->db))
        return questions_result(error, APP_INVALID_STATE);
    if (!config || !out) return questions_result(error, APP_INVALID_PAYLOAD);
    /* Đề tùy chọn có một phần duy nhất dùng thời lượng chủ phòng nhập. Đề JLPT đọc các phần định
     * sẵn từ bảng jlpt_test_sections.
     */
    if (config->exam_format == FORMAT_CUSTOM) {
        if (!config->duration_seconds.has_value || config->duration_seconds.value <= 0 ||
            config->duration_seconds.value > NQ_MAX_SAFE_INTEGER)
            return questions_result(error, APP_INVALID_PAYLOAD);
        Section *section = malloc(sizeof *section);
        if (!section) return questions_result(error, APP_INTERNAL_ERROR);
        *section = (Section){ 1, SECTION_CUSTOM, config->duration_seconds.value, 0 };
        *out = (SectionList){ section, 1 };
        return questions_result(error, APP_OK);
    }
    const char *level = jlpt_level_name(config->jlpt_level);
    if (!level || config->exam_format != FORMAT_JLPT) return questions_result(error, APP_INVALID_PAYLOAD);
    SectionList result = { .items = calloc(3, sizeof *result.items) };
    if (!result.items) return questions_result(error, APP_INTERNAL_ERROR);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    int rc = sqlite3_prepare_v2(services->db, "SELECT position,section_code,duration_seconds "
        "FROM jlpt_test_sections WHERE jlpt_level=?1 ORDER BY position", -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, level, -1, SQLITE_STATIC);
    /* offset là số giây tính từ đầu bài đến đầu phần. Ví dụ phần 1 dài 600 giây thì phần 2 mở ở
     * giây thứ 600.
     */
    int64_t offset = 0;
    if (rc == SQLITE_OK) {
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            const int section = lookup(column(stmt, 1), section_codes, 5);
            const int64_t duration = sqlite3_column_int64(stmt, 2);
            if (result.count == 3 || section <= SECTION_CUSTOM ||
                sqlite3_column_int64(stmt, 0) != (int64_t)result.count + 1 ||
                duration <= 0 || duration > NQ_MAX_SAFE_INTEGER - offset) { rc = SQLITE_ERROR; break; }
            result.items[result.count] = (Section){ (int64_t)result.count + 1, (SectionCode)section, duration, offset };
            ++result.count;
            offset += duration;
        }
    }
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    AppErrorCode code = questions_db_result(rc);
    if (code == APP_OK && result.count == 0) code = APP_INTERNAL_ERROR;
    if (code == APP_OK && config->duration_seconds.has_value && config->duration_seconds.value != offset)
        code = APP_INVALID_PAYLOAD;
    if (code == APP_OK) *out = result;
    else section_list_free(&result);
    return questions_result(error, code);
}

/**
 * @brief Đọc ứng viên hợp lệ theo cấu hình và phần thi trong cùng transaction với lần ghép.
 * @par Luồng gọi
 * service_exam_plan_build_tx() / service_exam_room_versions_store_tx() → repo_question_candidates_load_tx().
 *
 * @param[in,out] services Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần
 *   server do bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] config Cấu hình cấp JLPT, thời lượng, chủ đề và chỉ tiêu chọn câu do bên gọi
 *   cung cấp.
 * @param[in] sections Các phần thi của cấu hình; nếu tham số là số, đây là số phần được phép
 *   khi ghép.
 * @param[out] out Ô của bên gọi nhận các câu đủ điều kiện từ kho khi thao tác có kết
 *   quả.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_STATE khi trạng thái hiện tại không
 *   cho phép; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai; mã từ bước được gọi nếu lỗi
 *   phát sinh ở đó.
 */
AppErrorCode repo_question_candidates_load_tx(ServiceContext *services, const ExamConfig *config,
                                         const SectionList *sections, CandidateList *out, AppError *error)
{
    if (!services || !services->db || sqlite3_get_autocommit(services->db))
        return questions_result(error, APP_INVALID_STATE);
    if (!config || !sections || !sections->items || sections->count < 1 || sections->count > 3 || !out)
        return questions_result(error, APP_INVALID_PAYLOAD);
    sqlite3_stmt *stmt = NULL;
    /* Bước 1: Chuẩn bị câu lệnh SQL. Bước gắn tham số và chạy câu lệnh chỉ tiếp tục khi SQLite
     * trả trạng thái phù hợp.
     */
    /* Nguồn ứng viên là các câu sẵn sàng trong exam_question_candidates. Bước này tải các câu phù
     * hợp, còn exam_selection mới chọn câu nào được đưa vào đề.
     */
    int rc = sqlite3_prepare_v2(services->db,
        "SELECT entry_id,coalesce(type_position,0),question_type,selection_difficulty,"
        "CASE WHEN ?3=0 THEN 1 ELSE s.position END "
        "FROM exam_inventory AS g LEFT JOIN jlpt_section_categories AS m"
        " ON ?3=1 AND m.category=g.category LEFT JOIN jlpt_test_sections AS s"
        " ON s.section_code=m.section_code AND s.jlpt_level=?1 "
        "WHERE (?1 IS NULL OR g.jlpt_level=?1) AND (?2 IS NULL OR g.topic_id=?2) "
        "AND (?3=0 OR (jlpt_options_valid AND s.position IS NOT NULL)) "
        "AND (?4=1 OR CASE selection_difficulty WHEN 1 THEN ?5 WHEN 2 THEN ?6 "
        "WHEN 3 THEN ?7 WHEN 4 THEN ?8 WHEN 5 THEN ?9 END > 0) ORDER BY entry_id",
        -1, &stmt, NULL);
    /* Bước 2: Gắn dữ liệu của lượt gọi vào tham số SQL trước khi chạy câu lệnh. */
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, jlpt_level_name(config->jlpt_level), -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = bind_topic(stmt, 2, config->topic_id);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 3, config->exam_format == FORMAT_JLPT);
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 4, config->selection_mode == SELECT_BY_TYPE);
    /* Loại câu vượt số câu ở bất kỳ mức độ khó nào, vì bộ đề phải khớp từng mức. */
    for (int i = 0; rc == SQLITE_OK && i < 5; ++i)
        rc = sqlite3_bind_int64(stmt, 5 + i, config->difficulty_quotas[i]);
    CandidateList result = {0};
    size_t capacity = 0;
    if (rc == SQLITE_OK) {
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            QuestionCandidate candidate = {
                .entry_id = sqlite3_column_int64(stmt, 0), .type_position = sqlite3_column_int64(stmt, 1),
                .question_type = question_type(column(stmt, 2)), .difficulty = sqlite3_column_int64(stmt, 3),
                .section_position = sqlite3_column_int64(stmt, 4)
            };
            if (candidate.entry_id <= 0 || candidate.section_position < 1 || candidate.section_position > (int64_t)sections->count) {
                rc = SQLITE_ERROR; break;
            }
            if (result.count == capacity) {
                if (capacity > SIZE_MAX / 2 / sizeof *result.items) { rc = SQLITE_NOMEM; break; }
                capacity = capacity ? 2 * capacity : 32;
                QuestionCandidate *items = realloc(result.items, capacity * sizeof *items);
                if (!items) { rc = SQLITE_NOMEM; break; }
                result.items = items;
            }
            result.items[result.count++] = candidate;
        }
    }
    /* Bước 3: Giải phóng câu lệnh SQLite khi không còn đọc hoặc ghi thêm qua câu lệnh này. */
    sqlite3_finalize(stmt);
    AppErrorCode code = questions_db_result(rc);
    if (code == APP_OK) *out = result;
    else candidate_list_free(&result);
    return questions_result(error, code);
}
