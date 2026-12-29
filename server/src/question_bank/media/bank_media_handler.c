/* Handler danh sách, xem trước và upload media ngân hàng câu hỏi. */
#include "bank_media_internal.h"
#include <string.h>
#include <sodium.h>


/**
 * @brief Xử lý BANK_LIST_ASSETS: đọc phân trang, gọi service lấy metadata media và trả danh sách JSON cùng cờ
 *   has_more.
 *
 * @par Luồng Client → Server — listBankAssets() → sendBankRequest() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 * @par Luồng Client → Server — previewBankAsset() → previewAsset() → previewBankMedia() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INTERNAL_ERROR khi không hoàn tất được bước
 *   nội bộ; mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
AppErrorCode handle_bank_list_assets(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    AppErrorCode code=bank_handler_prepare(r,ACTION_BANK_LIST_ASSETS,n,o,e,x); Pagination page={0}; BankAssetPage result={0}; json_t *items=NULL;
    if (code==APP_OK) code=protocol_validate_request_payload(r->action,r->payload);
    if (code==APP_OK) code=bank_handler_read_page(r->payload,&page);
    if (code==APP_OK) code=service_bank_list_assets(s,c,&page,n,&result,x);
    if (code == APP_OK) {
        items = bank_handler_assets_json(result.items, result.count);
        code = bank_handler_respond(r, n, items ? bank_handler_page_json(items, result.page, result.has_more) : NULL, o, x);
    }
    json_decref(items); bank_asset_page_free(&result); return bank_error(x,code);
}


/**
 * @brief Xử lý BANK_GET_ASSET_CHUNK để admin xem trước media: đọc ID, offset và độ dài rồi trả một đoạn dữ
 *   liệu dưới dạng base64.
 *
 * @par Luồng Client → Server — previewBankAsset() → previewAsset() → previewBankMedia() → BANK_GET_ASSET_CHUNK → handle_bank_get_asset_chunk() → service_bank_get_asset_chunk() → repo_bank_find_asset_tx() → asset_read_chunk()
 *
 * Repository đọc metadata từ SQLite. asset_read_chunk() đọc dữ liệu từ tệp.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_get_asset_chunk(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Kiểm tra envelope/payload, đọc asset_id, offset và length mặc định nếu vắng. */
    AppErrorCode code=bank_handler_prepare(r,ACTION_BANK_GET_ASSET_CHUNK,n,o,e,x); BankAssetChunk result={0};
    if (code==APP_OK) code=protocol_validate_request_payload(r->action,r->payload);
    if (code==APP_OK) {
        const json_t *length=json_object_get(r->payload,"length");
        BankAssetChunkInput input={bank_handler_wire_text(json_object_get(r->payload,"asset_id")),json_integer_value(json_object_get(r->payload,"offset")),length?json_integer_value(length):NQ_MAX_ASSET_CHUNK_BYTES};
        /* Bước 2: Gọi service đọc chunk, dựng response có Base64, kích thước và eof khi thành công. */
        code=service_bank_get_asset_chunk(s,c,&input,n,&result,x);
    }
    if (code==APP_OK) code=bank_handler_respond(r,n,json_pack("{s:s%,s:I,s:I,s:s%,s:b}","asset_id",result.asset_id.data,result.asset_id.length,
        "offset",(json_int_t)result.offset,"byte_size",(json_int_t)result.byte_size,
        "data_base64",result.data_base64.data,result.data_base64.length,"eof",(int)result.eof),o,x);
    /* Giải phóng cả dữ liệu base64 khi tạo phản hồi thất bại, không chỉ ở nhánh thành công. */
    /* Bước 3: Dọn BankAssetChunk tạm và trả mã xử lý. */
    bank_asset_chunk_free(&result); return bank_error(x,code);
}


/**
 * @brief Xử lý chung các lệnh upload BEGIN, CHUNK, FINISH và ABORT; kiểm tra payload, giải mã base64 cho
 *   CHUNK và gọi service tương ứng.
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi bước xử lý thành công; APP_INVALID_PAYLOAD khi tham số hoặc dữ liệu sai;
 *   mã từ bước được gọi nếu lỗi phát sinh ở đó.
 */
static AppErrorCode upload_handler(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,
    ProtocolAction action,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Kiểm tra envelope và payload theo action upload. */
    AppErrorCode code=bank_handler_prepare(r,action,n,o,e,x); BankUploadState state={0}; AssetMetadata asset={0};
    if (code==APP_OK) code=protocol_validate_request_payload(action,r->payload);
    /* Bước 2: BEGIN đọc metadata để mở upload; FINISH/ABORT dùng upload_id; CHUNK giải mã Base64 rồi chuyển offset/byte cho service. */
    if (code==APP_OK && action==ACTION_BANK_UPLOAD_BEGIN) {
        BankUploadInput input={.kind=!strcmp(json_string_value(json_object_get(r->payload,"kind")),"image")?ASSET_IMAGE:ASSET_AUDIO,
            .media_type=bank_handler_wire_text(json_object_get(r->payload,"media_type")),.byte_size=json_integer_value(json_object_get(r->payload,"byte_size"))};
        code=service_bank_upload_begin(s,c,s->bank_uploads,&input,n,&state,x);
    } else if (code==APP_OK) {
        StringView id=bank_handler_wire_text(json_object_get(r->payload,"upload_id"));
        if (action==ACTION_BANK_UPLOAD_FINISH) code=service_bank_upload_finish(s,c,s->bank_uploads,id,n,&asset,x);
        else if (action==ACTION_BANK_UPLOAD_ABORT) code=service_bank_upload_abort(s,c,s->bank_uploads,id,n,x);
        else {
            unsigned char bytes[NQ_MAX_ASSET_CHUNK_BYTES]; size_t length=0; StringView encoded=bank_handler_wire_text(json_object_get(r->payload,"data_base64"));
            /* Base64 sai hoặc giải mã ra 0 byte thì từ chối ngay, không gọi service ghi tệp. */
            if (sodium_base642bin(bytes,sizeof bytes,encoded.data,encoded.length,NULL,&length,NULL,sodium_base64_VARIANT_ORIGINAL)||!length) code=APP_INVALID_PAYLOAD;
            else code=service_bank_upload_chunk(s,c,s->bank_uploads,id,json_integer_value(json_object_get(r->payload,"offset")),bytes,length,n,&state,x);
        }
    }
    /* Bước 3: Dựng payload trạng thái upload, metadata asset hoặc object rỗng theo action đã xử lý. */
    if (code==APP_OK) {
        json_t *payload=action==ACTION_BANK_UPLOAD_ABORT?json_object():action==ACTION_BANK_UPLOAD_FINISH?json_pack("{s:o}","asset",bank_handler_asset_json(&asset)):
            json_pack("{s:s%,s:I,s:I,s:I}","upload_id",state.upload_id.data,state.upload_id.length,"next_offset",(json_int_t)state.next_offset,
                "byte_size",(json_int_t)state.byte_size,"expires_at",(json_int_t)state.expires_at);
        code=bank_handler_respond(r,n,payload,o,x);
    }
    /* Dọn cả hai loại kết quả tạm vì nhánh lỗi có thể xảy ra sau khi service đã cấp bộ nhớ. */
    /* Bước 4: Luôn dọn BankUploadState và AssetMetadata tạm trước khi trả mã lỗi. */
    bank_upload_state_free(&state); asset_metadata_free(&asset); return bank_error(x,code);
}

/**
 * @brief Tiếp nhận BANK_UPLOAD_BEGIN để yêu cầu mở một lượt tải media mới và trả mã upload cùng tiến độ ban
 *   đầu.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_BEGIN → handle_bank_upload_begin() → upload_handler() → service_bank_upload_begin() → open_upload()
 *
 * Mở tệp tạm sau khi xác minh phiên admin. Metadata được ghi ở BANK_UPLOAD_FINISH.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_upload_begin(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Chọn ACTION_BANK_UPLOAD_BEGIN để mở lượt tải lên. Ủy quyền parse, service và dựng response cho upload_handler, trả nguyên kết quả. */
    return upload_handler(s,c,r,n,ACTION_BANK_UPLOAD_BEGIN,o,e,x);
}

/**
 * @brief Tiếp nhận BANK_UPLOAD_CHUNK để chuyển một đoạn media tới luồng upload và trả tiến độ đã được server
 *   xác nhận.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_CHUNK → handle_bank_upload_chunk() → upload_handler() → service_bank_upload_chunk() → find_upload() → pwrite()
 *
 * Ghi từng phần vào tệp tạm sau khi kiểm tra phiên, chủ tải lên và offset.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_upload_chunk(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Chọn ACTION_BANK_UPLOAD_CHUNK để ghi tiếp dữ liệu tải lên. Ủy quyền parse, service và dựng response cho upload_handler, trả nguyên kết quả. */
    return upload_handler(s,c,r,n,ACTION_BANK_UPLOAD_CHUNK,o,e,x);
}

/**
 * @brief Tiếp nhận BANK_UPLOAD_FINISH để yêu cầu hoàn tất tệp đã tải lên và trả metadata của phiên bản media
 *   được đăng ký.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_FINISH → handle_bank_upload_finish() → upload_handler() → service_bank_upload_finish() → inspect_file() → publish_file() → repo_bank_insert_asset_tx() → repo_bank_find_asset_tx()
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_upload_finish(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Chọn ACTION_BANK_UPLOAD_FINISH để hoàn tất tệp và metadata. Ủy quyền parse, service và dựng response cho upload_handler, trả nguyên kết quả. */
    return upload_handler(s,c,r,n,ACTION_BANK_UPLOAD_FINISH,o,e,x);
}

/**
 * @brief Tiếp nhận BANK_UPLOAD_ABORT để yêu cầu hủy lượt tải chưa hoàn tất và trả phản hồi xác nhận khi
 *   service xử lý thành công.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadAsset() → uploadBankMedia() → BANK_UPLOAD_ABORT → handle_bank_upload_abort() → upload_handler() → service_bank_upload_abort() → find_upload() → unlink_owned() → release_upload()
 *
 * Hủy tệp tạm và giải phóng lượt tải sau khi kiểm tra phiên và quyền sở hữu.
 *
 * @param[in,out] s Bối cảnh dịch vụ giữ kết nối SQLite, kho phiên và các thành phần server do
 *   bên gọi cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] c Thông tin nhận diện kết nối và phiên mà tầng mạng đã gắn vào request do bên
 *   gọi cung cấp.
 * @param[in] r Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung cấp.
 * @param[in] n Giá trị <code>n</code> do bên gọi truyền vào.
 * @param[in,out] o Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[in] e Lô sự kiện, để bên gọi phát sau khi phần ghi dữ liệu chốt thành công do bên
 *   gọi cung cấp.
 * @param[in] x Mã và chi tiết lỗi dùng để dựng phản hồi nếu bên gọi cần do bên gọi cung cấp.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
AppErrorCode handle_bank_upload_abort(ServiceContext *s,const RequestContext *c,const ProtocolRequest *r,int64_t n,ProtocolResponse *o,EventBatch *e,AppError *x)
{
    /* Bước 1: Chọn ACTION_BANK_UPLOAD_ABORT để hủy lượt tải lên. Ủy quyền parse, service và dựng response cho upload_handler, trả nguyên kết quả. */
    return upload_handler(s,c,r,n,ACTION_BANK_UPLOAD_ABORT,o,e,x);
}
