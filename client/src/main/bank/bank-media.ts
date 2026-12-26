/**
 * @file bank-media.ts
 * @brief Truyền media của ngân hàng câu hỏi qua các request đã kiểm tra phiên admin.
 */
import { createHash } from 'node:crypto'
import type { BankUploadProgress } from '../../shared/ipc'
import type { AssetMetadata } from '../../shared/models'
import { DEFAULT_BANK_MAX_FILE_BYTES, type BankAction, type RequestPayloads, type ResponsePayloads } from '../../shared/protocol'
import { RequestError } from '../network/request-broker'

export type BankSender = <A extends BankAction>(action: A, input: RequestPayloads[A]) => Promise<ResponsePayloads[A]>

export interface UploadState {
  id?: string
  cancelled: boolean
  finishing: boolean
}

/**
 * @brief Tải tệp lên theo từng phần và kiểm tra metadata server trả về.
 *
 * @par Luồng Client → Server — uploadBankAsset() → uploadBankMedia() → BANK_UPLOAD_BEGIN → handle_bank_upload_begin() → service_bank_upload_begin() → open_upload()
 * @par Luồng Client → Server — uploadBankAsset() → uploadBankMedia() → BANK_UPLOAD_CHUNK → handle_bank_upload_chunk() → service_bank_upload_chunk() → find_upload() → pwrite()
 * @par Luồng Client → Server — uploadBankAsset() → uploadBankMedia() → BANK_UPLOAD_FINISH → handle_bank_upload_finish() → service_bank_upload_finish() → inspect_file() → publish_file() → repo_bank_insert_asset_tx()
 * @par Luồng Client → Server — uploadBankAsset() → uploadBankMedia() → BANK_UPLOAD_ABORT → handle_bank_upload_abort() → service_bank_upload_abort() → find_upload() → unlink_owned() → release_upload()
 *
 * Các handler dùng upload_handler(). Sau kiểm tra phiên admin, BEGIN mở tệp tạm, CHUNK ghi từng phần và
 * FINISH lưu metadata.
 * ABORT là nhánh dọn tệp khi hủy hoặc gặp lỗi, chỉ thử khi có upload_id và phiên vẫn khớp.
 */
export async function uploadBankMedia(
  send: BankSender, current: () => boolean, state: UploadState,
  bytes: Buffer, kind: 'image' | 'audio', media_type: string,
  progress: ReadonlySet<(value: BankUploadProgress) => void>,
): Promise<AssetMetadata> {
  /**
   * @brief Dừng vòng upload nếu người dùng đã yêu cầu hủy.
   */
  const check = () => {
    // Bước 1: Ném UPLOAD_CANCELLED để luồng upload thử dọn tài nguyên server.
    if (state.cancelled) throw new RequestError('UPLOAD_CANCELLED', '')
  }
  /**
   * @brief Phát tiến độ upload cho các listener của thao tác hiện tại.
   * @param sent Số byte upload đã được xác nhận tại thời điểm thông báo.
   * @param phase Pha uploading hoặc finishing.
   */
  const notify = (sent: number, phase: BankUploadProgress['phase']) => {
    // Bước 1: Chỉ gửi sent/total/phase khi phiên còn khớp và cô lập lỗi listener.
    // Bỏ lỗi của từng listener để việc cập nhật giao diện không làm hủy lượt tải.
    if (current()) for (const listener of progress) { try { listener({ sent, total: bytes.length, phase }) } catch {} }
  }
  try {
    check()
    // Bước 4: Mở upload, giữ upload_id nội bộ và xác nhận offset đầu bằng không.
    const begin = await send('BANK_UPLOAD_BEGIN', { kind, media_type, byte_size: bytes.length })
    state.id = begin.upload_id
    // Sai offset đầu hoặc kích thước thì dừng trước khi gửi dữ liệu vào một lượt tải không khớp.
    if (begin.next_offset !== 0 || begin.byte_size !== bytes.length) throw new RequestError('INTERNAL_ERROR', '')
    notify(0, 'uploading')
    // Bước 5: Gửi lần lượt chunk tối đa 49152 byte; đối chiếu offset và phát tiến độ.
    for (let offset = 0; offset < bytes.length;) {
      check()
      const chunk = bytes.subarray(offset, offset + 49152)
      const next: ResponsePayloads['BANK_UPLOAD_CHUNK'] = await send('BANK_UPLOAD_CHUNK', { upload_id: state.id, offset, data_base64: chunk.toString('base64') })
      // Chỉ tiến tới phần tiếp theo khi server xác nhận đúng ID và đủ số byte vừa gửi.
      if (next.upload_id !== state.id || next.byte_size !== bytes.length || next.next_offset !== offset + chunk.length)
        throw new RequestError('INTERNAL_ERROR', '')
      offset = next.next_offset; notify(offset, 'uploading')
    }
    // Bước 6: Khóa hủy khi FINISH; đối chiếu kích thước, loại và SHA-256 của kết quả.
    check(); state.finishing = true; notify(bytes.length, 'finishing')
    const { asset } = await send('BANK_UPLOAD_FINISH', { upload_id: state.id })
    // FINISH có thể đã lưu tệp. Nếu metadata không khớp, báo chưa rõ kết quả để tránh tự tải trùng.
    if (asset.byte_size !== bytes.length || asset.kind !== kind || asset.sha256 !== createHash('sha256').update(bytes).digest('hex'))
      throw new RequestError('OUTCOME_UNKNOWN', '')
    return asset
  } catch (error) {
    // Bước 7: Khi lỗi, chỉ thử ABORT nếu kết nối vẫn thuộc cùng phiên.
    // Giữ nguyên kết quả phía server bằng cách không gửi lại BEGIN/CHUNK/FINISH.
    // ABORT chỉ để dọn tệp tạm. Nếu ABORT cũng thất bại, vẫn trả lỗi ban đầu cho bên gọi.
    if (state.id && current()) { try { await send('BANK_UPLOAD_ABORT', { upload_id: state.id }) } catch {} }
    throw error
  }
}

/**
 * @brief Tải và kiểm tra tệp trong kho để quản trị viên xem trước.
 *
 * @par Luồng Client → Server — previewBankAsset() → previewBankMedia() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
 * @par Luồng Client → Server — previewBankAsset() → previewBankMedia() → BANK_GET_ASSET_CHUNK → handle_bank_get_asset_chunk() → service_bank_get_asset_chunk() → repo_bank_find_asset_tx() → asset_read_chunk()
 *
 * Main tìm metadata trong danh sách phân trang rồi yêu cầu từng phần của tệp.
 */
export async function previewBankMedia(send: BankSender, id: string): Promise<{ metadata: AssetMetadata; bytes: Uint8Array }> {
  let metadata: AssetMetadata | undefined
  // Bước 3: Duyệt trang metadata đến đúng asset; dừng khi hết danh sách hoặc phân trang sai.
  for (let offset = 0; !metadata;) {
    const page = await send('BANK_LIST_ASSETS', { limit: 100, offset })
    metadata = page.items.find(item => item.id === id)
    if (metadata || !page.has_more) break
    // Trang rỗng nhưng còn dữ liệu hoặc offset sai sẽ khiến vòng lặp không tiến hoặc bỏ sót tệp.
    if (!page.items.length || page.offset !== offset) throw new RequestError('INTERNAL_ERROR', '')
    offset += page.items.length
  }
  if (!metadata) throw new RequestError('ASSET_NOT_FOUND', '')
  // Kiểm tra giới hạn trước khi cấp bộ đệm theo kích thước server trả về.
  if (metadata.byte_size > DEFAULT_BANK_MAX_FILE_BYTES) throw new RequestError('PAYLOAD_TOO_LARGE', '')
  // Bước 4: Giới hạn kích thước, cấp bộ đệm và ghép chunk sau khi kiểm tra ID/offset/base64/EOF.
  const bytes = Buffer.alloc(metadata.byte_size)
  for (let offset = 0; offset < bytes.length;) {
    const chunk = await send('BANK_GET_ASSET_CHUNK', { asset_id: id, offset, length: 49152 })
    const data = Buffer.from(chunk.data_base64, 'base64')
    // Từ chối phần sai vị trí, sai độ dài hoặc báo hết tệp quá sớm trước khi chép vào bộ đệm.
    if (chunk.asset_id !== id || chunk.offset !== offset || chunk.byte_size !== bytes.length || !data.length
      || data.length > 49152 || offset + data.length > bytes.length || data.toString('base64') !== chunk.data_base64
      || chunk.eof !== (offset + data.length === bytes.length)) throw new RequestError('INTERNAL_ERROR', '')
    data.copy(bytes, offset); offset += data.length
  }
  // Bước 5: So sánh SHA-256 rồi mới trả bytes và metadata cho Renderer.
  // Không chuyển dữ liệu cho Renderer nếu nội dung ghép lại khác bản đã lưu.
  if (createHash('sha256').update(bytes).digest('hex') !== metadata.sha256) throw new RequestError('INTERNAL_ERROR', '')
  return { metadata, bytes: new Uint8Array(bytes) }
}
