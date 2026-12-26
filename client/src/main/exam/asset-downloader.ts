/**
 * @file asset-downloader.ts
 * @brief Tải media của đề, kiểm tra từng chunk và SHA-256 của toàn bộ tệp.
 */
import { createHash } from 'node:crypto'
import { DEFAULT_BANK_MAX_FILE_BYTES, type ResponsePayloads } from '../../shared/protocol'
import type { IpcResult } from '../../shared/ipc'
import { record, requestChecks } from '../network/wire-validation'
import { roomExamMessages, type RoomExamRequests } from '../rooms/room-exam-requests'

export class AssetDownloader {
  private assetDownloads = 0
  constructor(private readonly requests: RoomExamRequests) {}

  /**
   * @brief Tải và ghép media của đề bằng API GET_ASSET có kiểm tra chunk.
   *
   * @par Luồng Client → Server — downloadAsset() → GET_ASSET → handle_get_asset() → exam_get_asset() → asset_find_for_section_tx() → asset_read_chunk()
   *
   * Server tra quyền truy cập và metadata trong SQLite rồi đọc dữ liệu từ tệp. Main kiểm tra SHA-256 sau
   * khi ghép đủ các phần.
   *
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Promise bytes đã kiểm tra SHA-256 hoặc lỗi; giới hạn hai lượt tải đồng thời.
   */
  async downloadAsset(input: unknown): Promise<IpcResult<Uint8Array>> {
    // Bước 1: Kiểm tra metadata đầu vào, review, kích thước và giới hạn số lượt tải.
    /**
     * @brief Tạo lỗi IPC cho lượt tải media của đề.
     * @param code Mã lỗi cố định dùng phân loại ở tầng gọi.
     * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
     * @return Kết quả ok=false với mã và thông báo do bước kiểm tra cung cấp.
     */
    const fail = (code: string, message: string): IpcResult<never> => /* Bước 1: Tạo lỗi IPC cho lượt tải media của đề. */ ({ ok: false, error: { code, message, details: {} } })
    if (!record(input)) return fail('INVALID_PAYLOAD', 'Dữ liệu tệp không hợp lệ.')
    const { exam_id, asset_id, byte_size, sha256, review } = input
    if (typeof exam_id !== 'number' || !Number.isSafeInteger(exam_id) || exam_id <= 0
      || typeof asset_id !== 'string' || !requestChecks.GET_ASSET({ exam_id, asset_id, offset: 0 })
      || (review !== undefined && typeof review !== "boolean")
      || typeof byte_size !== 'number' || !Number.isSafeInteger(byte_size) || byte_size <= 0
      || typeof sha256 !== 'string' || !/^[a-f0-9]{64}$/.test(sha256))
      return fail('INVALID_PAYLOAD', 'Dữ liệu tệp không hợp lệ.')
    // Từ chối tệp quá lớn hoặc lượt tải thứ ba trước khi giữ tài nguyên cho kết nối.
    if (byte_size > DEFAULT_BANK_MAX_FILE_BYTES) return fail('PAYLOAD_TOO_LARGE', 'Tệp của đề thi quá lớn.')
    if (this.assetDownloads >= 2) return fail('REQUEST_LIMIT', 'Đang tải tệp khác. Vui lòng thử lại.')
    // Bước 2: Chụp epoch/generation và giữ một suất tải trong try/finally.
    const generation = this.requests.network.connectionGeneration, epoch = this.requests.accountEpoch
    this.assetDownloads++
    try {
      // Bước 3: Khởi tạo kiểm tra SHA-256 và tải tuần tự chunk tối đa 49152 byte.
      const hash = createHash('sha256')
      let bytes: Uint8Array | undefined
      for (let offset = 0; offset < byte_size;) {
        // Không ghép các phần tải từ hai phiên hoặc hai kết nối khác nhau.
        if (generation !== this.requests.network.connectionGeneration || epoch !== this.requests.accountEpoch)
          return fail('CONNECTION_CLOSED', roomExamMessages.CONNECTION_CLOSED)
        const length = Math.min(49152, byte_size - offset)
        const result: IpcResult<ResponsePayloads['GET_ASSET']> = await this.requests.send('GET_ASSET', { exam_id, asset_id, offset, length, ...(review === true ? { review } : {}) })
        // Giữ mã lỗi từ yêu cầu tải chunk để giao diện biết nguyên nhân. Các byte đã ghép của lượt này bị bỏ.
        if (!result.ok) return result
        const part: ResponsePayloads['GET_ASSET'] = result.data
        const chunk = Buffer.from(part.data_base64, 'base64')
        // Bước 4: Đối chiếu exam/asset/offset/kích thước/base64/EOF trước khi ghép và cập nhật hash.
        // Bỏ toàn bộ kết quả nếu ID, vị trí hoặc dấu kết thúc sai, kể cả khi đã nhận được một phần tệp.
        if (part.exam_id !== exam_id || part.asset_id !== asset_id || part.offset !== offset
          || part.byte_size !== byte_size || !chunk.length || chunk.length > length
          || chunk.toString('base64') !== part.data_base64 || part.eof !== (offset + chunk.length === byte_size))
          return fail('INTERNAL_ERROR', 'Dữ liệu tệp của đề thi không khớp.')
        bytes ??= new Uint8Array(byte_size)
        bytes.set(chunk, offset)
        hash.update(chunk)
        offset += chunk.length
      }
      // Bước 5: Kiểm tra hash toàn bộ rồi trả Uint8Array; luôn trả lại suất tải khi kết thúc.
      // Từng phần hợp lệ vẫn có thể thuộc nội dung khác. Chỉ trả tệp khi giá trị băm cuối khớp.
      if (!bytes || hash.digest('hex') !== sha256)
        return fail('INTERNAL_ERROR', 'Kiểm tra dữ liệu tệp của đề thi thất bại.')
      return { ok: true, data: bytes }
    } finally {
      this.assetDownloads--
    }
  }
}
