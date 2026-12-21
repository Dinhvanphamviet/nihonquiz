/*
 * Tệp: history_handler.c
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Adapter LIST_MY_EXAMS/GET_HISTORY; không đăng ký router hoặc gửi socket.
 */
#include "history_internal.h"
#include <string.h>

/** Giữ timestamp chưa có giá trị ở dạng JSON null. */
static json_t *nullable_json(NullableInt value)
{ return value.has_value ? json_integer(value.value) : json_null(); }

/** Chỉ đưa các trường MyExamSummary của V1 ra wire. */
static json_t *exam_json(const MyExamSummary *item)
{
    return json_pack("{s:I,s:s,s:o,s:s,s:o,s:o,s:o}", "exam_id", (json_int_t)item->exam_id,
        "mode", history_modes[item->mode], "room_code", item->room_code.data ? json_stringn(item->room_code.data, item->room_code.length) : json_null(),
        "status", history_statuses[item->status], "started_at", nullable_json(item->started_at),
        "deadline_at", nullable_json(item->deadline_at), "submitted_at", nullable_json(item->submitted_at));
}

/** Chỉ trả số câu đúng/tổng câu từ snapshot, không trả đáp án đúng hoặc transcript. */
static json_t *result_json(const Result *item)
{
    return protocol_result_json(item);
}

/** Dựng trang JSON sở hữu mới và dọn cây dở nếu thiếu bộ nhớ/UTF-8 không hợp lệ. */
static json_t *page_json(const MyExamPage *exams, const HistoryPage *history)
{
    json_t *items = json_array(); if (!items) return NULL;
    size_t count = history ? history->count : exams->count;
    for (size_t i = 0; i < count; ++i) {
        json_t *item = history ? result_json(&history->items[i]) : exam_json(&exams->items[i]);
        if (!item) { json_decref(items); return NULL; }
        if (json_array_append_new(items, item)) { json_decref(items); return NULL; }
    }
    Pagination page = history ? history->page : exams->page;
    return json_pack("{s:o,s:I,s:I,s:b}", "items", items, "limit", (json_int_t)page.limit,
        "offset", (json_int_t)page.offset, "has_more", history ? history->has_more : exams->has_more);
}

/** Chuẩn hóa request đã qua validator, gọi service rồi kiểm cả envelope trước khi bàn giao response. */
static AppErrorCode handle_page(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                 int64_t now, bool history, ProtocolResponse *out, EventBatch *events, AppError *error)
{
    ProtocolAction action = history ? ACTION_GET_HISTORY : ACTION_LIST_MY_EXAMS;
    if (!request || !out || request->action != action) return history_error(error, APP_INVALID_PAYLOAD);
    AppErrorCode code = protocol_validate_request_payload(action, request->payload);
    if (code != APP_OK) return history_error(error, code);
    /* Bước 1: chỉ omit dùng mặc định; null hoặc sai kiểu đã bị validator từ chối. */
    const json_t *limit = json_object_get(request->payload, "limit"), *offset = json_object_get(request->payload, "offset");
    Pagination page = {limit ? json_integer_value(limit) : 20, offset ? json_integer_value(offset) : 0};
    const json_t *filter = json_object_get(request->payload, history ? "mode" : "status");
    MyExamPage exams = {0}; HistoryPage results = {0};
    if (history) {
        HistoryFilter input = {.page = page, .has_mode = filter != NULL};
        if (filter) input.mode = strcmp(json_string_value(filter), "room") == 0 ? MODE_ROOM : MODE_PRACTICE;
        code = history_get(services, context, &input, now, &results, events, error);
    } else {
        MyExamsFilter input = {.page = page, .has_status = filter != NULL};
        if (filter) for (int i = 0; i < 3; ++i) if (!strcmp(json_string_value(filter), history_statuses[i])) input.status = (ExamStatus)i;
        code = history_list_my_exams(services, context, &input, now, &exams, events, error);
    }
    /* Bước 2: dựng response sở hữu độc lập; không phụ thuộc vòng đời trang hoặc request. */
    if (code == APP_OK) {
        json_t *payload = page_json(history ? NULL : &exams, history ? &results : NULL);
        code = payload ? protocol_build_success(request, payload, now, out, error) : history_error(error, APP_INTERNAL_ERROR);
        if (code == APP_INVALID_PAYLOAD) code = history_error(error, APP_INTERNAL_ERROR);
        json_decref(payload);
    }
    /* Bước 3: dữ liệu nhập offline có mã phòng dài; đo toàn envelope, không gửi trang dở hoặc vượt frame. */
    if (code == APP_OK) {
        OwnedBytes bytes = {0}; code = protocol_response_encode(out, &bytes, error); owned_bytes_free(&bytes);
        if (code == APP_INVALID_PAYLOAD) code = history_error(error, APP_INTERNAL_ERROR);
        if (code != APP_OK) protocol_response_free(out);
    }
    my_exam_page_free(&exams); history_page_free(&results); return code;
}

/** Nhận LIST_MY_EXAMS đã parse; xem contract quyền/ownership và bàn giao router tại history.h. */
AppErrorCode handle_list_my_exams(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                 int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{ return handle_page(services, context, request, now, false, out, events, error); }

/** Nhận GET_HISTORY đã parse; không phát event hoặc thao tác socket. */
AppErrorCode handle_get_history(ServiceContext *services, const RequestContext *context, const ProtocolRequest *request,
                                 int64_t now, ProtocolResponse *out, EventBatch *events, AppError *error)
{ return handle_page(services, context, request, now, true, out, events, error); }
