/*
 * Tệp: validation_internal.h
 * Người phụ trách: Đinh Văn Phạm Việt
 * Tổng quan: Kiểm tra dữ liệu JSON trên dây, dùng nội bộ codec/message.
 */
#ifndef NIHONQUIZ_PROTOCOL_VALIDATION_INTERNAL_H
#define NIHONQUIZ_PROTOCOL_VALIDATION_INTERNAL_H
#include "protocol.h"
/**
 * Kiểm tra đệ quy chuỗi UTF-8, NUL và số hữu hạn trước khi dùng JSON trên dây.
 * @param value Cây JSON được mượn, không bị thay đổi.
 * @return true khi dữ liệu hợp lệ; false khi sai dữ liệu hoặc không kiểm tra được chuỗi.
 */
bool protocol_json_wire_valid(const json_t *value);
/**
 * Kiểm tra request_id hoặc tên action theo định dạng ASCII của protocol.
 * @param text Byte chuỗi được mượn, không cần NUL kết thúc.
 * @param length Độ dài chuỗi, trong khoảng 1 đến 64 byte.
 * @param action true để kiểm tra tên action; false để kiểm tra request_id.
 * @return true khi đúng định dạng, false khi sai hoặc text là NULL.
 */
bool protocol_identifier_valid(const char *text, size_t length, bool action);
/**
 * Kiểm tra kiểu/trường payload theo action, không kiểm tra quyền, catalog hoặc dữ liệu DB.
 * @param action Action đã được nhận diện.
 * @param payload Object JSON được mượn, không bị thay đổi.
 * @return APP_OK, APP_INVALID_PAYLOAD hoặc APP_UNKNOWN_ACTION.
 */
AppErrorCode protocol_validate_request_payload(ProtocolAction action, const json_t *payload);
#endif
