/**
 * @file controller.ts
 * @brief Gọi API quản trị kho và truyền media theo chunk từ Electron Main.
 */
import { createHash } from 'node:crypto'
import type { AuthController } from '../auth/controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request'
import { requestChecks, record } from '../network/wireValidation'
import type { IpcResult, BankUploadProgress } from '../../shared/ipc'
import type { AssetMetadata } from '../../shared/models'
import type { BankAction, RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { DEFAULT_BANK_MAX_FILE_BYTES } from '../../shared/protocol'
import { BANK_METHODS } from '../../shared/channels'
export type BankMethodAction = typeof BANK_METHODS[keyof typeof BANK_METHODS]
type Send = <A extends BankAction>(action: A, input: RequestPayloads[A]) => Promise<ResponsePayloads[A]>
const writes = new Set<BankAction>(['BANK_CREATE_GROUP', 'BANK_UPDATE_GROUP', 'BANK_SET_GROUP_ACTIVE'])
const messages: Record<string, string> = {
  AUTH_REQUIRED: 'Vui lòng đăng nhập lại.', INVALID_SESSION: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  FORBIDDEN: 'Chỉ quản trị viên được quản lý kho câu hỏi.', CONNECTION_CLOSED: 'Kết nối đã thay đổi. Hãy kết nối lại rồi tải lại kho.',
  INVALID_PAYLOAD: 'Thông tin chưa hợp lệ. Hãy kiểm tra nội dung, lựa chọn, chủ đề và các mã tham chiếu.',
  QUESTION_NOT_FOUND: 'Nhóm câu hỏi không còn tồn tại. Hãy tải lại danh sách.', ASSET_NOT_FOUND: 'Không tìm thấy tệp media.',
  INVALID_STATE: 'Thao tác không còn phù hợp. Hãy tải lại dữ liệu trước khi thử lại.',
  SERVER_BUSY: 'Máy chủ đang bận. Vui lòng thử lại sau.', REQUEST_LIMIT: 'Có nhiều yêu cầu đang chờ. Vui lòng chờ một chút.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng tải lại dữ liệu.',
  PAYLOAD_TOO_LARGE: 'Dữ liệu quá lớn. Tệp tải lên hoặc xem trước tối đa 100 MB; nội dung nhóm cũng cần nằm trong giới hạn máy chủ.',
  OUTCOME_UNKNOWN: 'Chưa xác nhận được kết quả. Hãy tải lại kho và kiểm tra trước khi thực hiện lại.',
  UPLOAD_CANCELLED: 'Đã hủy tải tệp lên.', INTERNAL_ERROR: 'Chưa thể hoàn tất thao tác với kho. Vui lòng thử lại.',
}
/**
 * @brief Tạo kết quả IPC lỗi cho thao tác quản trị kho.
 * @param code Mã lỗi cố định dùng phân loại ở tầng gọi.
 * @return Kết quả ok=false với mã và thông báo an toàn.
 */
const failure = (code: string): IpcResult<never> => /* Bước 1: Tạo kết quả IPC lỗi cho thao tác quản trị kho. */ ({ ok: false, error: { code, message: messages[code] ?? messages.INTERNAL_ERROR, details: {} } })

/** Fixed admin APIs; tokens, upload IDs, file paths and raw transport remain in Main. */
export class BankController {
  private epoch = 0
  private disposed = false
  private writing = false
  private previewing = false
  private upload: { id?: string; cancelled: boolean; finishing: boolean } | null = null
  private readonly progress = new Set<(value: BankUploadProgress) => void>()
  private readonly unsubscribe: () => void
  /**
   * @brief Theo dõi thay đổi tài khoản để loại các thao tác kho cũ.
   * @param network TCP client dùng chung do Main khởi tạo.
   * @param auth Controller quản lý trạng thái đăng nhập.
   */
  constructor(private readonly network: TcpClient, private readonly auth: AuthController) {
    // Bước 1: Tăng epoch mỗi khi auth đổi, giúp phản hồi cũ không áp dụng sang tài khoản mới.
    this.unsubscribe = auth.onAuthState(() => { ++this.epoch })
  }
  /**
   * @brief Đăng ký theo dõi tiến độ tải media lên.
   * @param listener Hàm nhận thông báo đã được giới hạn dữ liệu công khai.
   * @return Hàm hủy listener tiến độ.
   */
  onProgress(listener: (value: BankUploadProgress) => void): () => void {
    // Bước 1: Thêm listener vào tập tiến độ.
    this.progress.add(listener);
    // Bước 2: Trả hàm xóa listener khi UI không còn theo dõi.
    return () => { this.progress.delete(listener) }
  }
  /**
   * @brief Bao thao tác kho bằng kiểm tra admin và kiểm soát kết quả bất đồng bộ.
   * @param write Thao tác có ghi dữ liệu và cần khóa/đánh dấu kết quả chưa xác định hay không.
   * @param operation Thao tác hoặc ngữ cảnh được kiểm tra theo hợp đồng của hàm.
   * @return Kết quả IPC của operation hoặc lỗi đã chuẩn hóa.
   */
  private async run<T>(write: boolean, operation: (send: Send, current: () => boolean) => Promise<T>): Promise<IpcResult<T>> {
    // Bước 1: Kiểm tra transport, đăng nhập, vai trò admin và khóa ghi.
    if (this.disposed || this.network.state !== 'connected') return failure('CONNECTION_CLOSED')
    const state = this.auth.getAuthState()
    if (state.status !== 'authenticated') return failure('AUTH_REQUIRED')
    if (state.user?.role !== 'admin') return failure('FORBIDDEN')
    if (write && this.writing) return failure('INVALID_STATE')
    // Bước 2: Chụp epoch/generation và tạo điều kiện current cho toàn bộ thao tác.
    const epoch = this.epoch, generation = this.network.connectionGeneration
    /**
     * @brief Kiểm tra thao tác kho còn thuộc controller, tài khoản và socket hiện tại.
     * @return true khi epoch/generation/trạng thái xác thực còn khớp.
     */
    const current = () => /* Bước 1: Kiểm tra thao tác kho còn thuộc controller, tài khoản và socket hiện tại. */ !this.disposed && this.epoch === epoch && this.network.connectionGeneration === generation
      && this.network.state === 'connected' && this.auth.getAuthState().status === 'authenticated'
    // Bước 3: Theo dõi đã gửi request hay chưa và giữ khóa ghi khi cần.
    let sent = false
    if (write) this.writing = true
    // Bước 4: Cấp hàm send kiểm tra current cả trước và sau mỗi request.
    /**
     * @brief Gửi một request kho trong ngữ cảnh thao tác đã kiểm tra.
     * @param action Tên thao tác được phép gửi theo giao thức.
     * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
     * @return Promise payload hoặc lỗi có cờ kết quả chưa xác định khi phù hợp.
     */
    const send: Send = async (action, input) => {
      // Bước 1: Ngăn gửi trên ngữ cảnh cũ, đánh dấu đã bắt đầu gửi.
      if (!current()) throw new RequestError('CONNECTION_CLOSED', '', write && sent)
      sent = true
      // Bước 2: Chờ response rồi kiểm tra current một lần nữa trước khi trả dữ liệu.
      const data = await this.network.sendRequest(action, input)
      if (!current()) throw new RequestError('CONNECTION_CLOSED', '', write)
      return data
    }
    // Bước 5: Chạy operation; chuẩn hóa lỗi, phân biệt OUTCOME_UNKNOWN và luôn gỡ khóa ghi.
    try { return { ok: true, data: await operation(send, current) } }
    catch (error) {
      const same = current()
      if (same) this.auth.handleAuthenticatedRequestFailure(error, generation)
      const uncertain = write && sent && (!same || error instanceof RequestError && error.outcomeUnknown)
      const code = uncertain ? 'OUTCOME_UNKNOWN' : !same ? 'CONNECTION_CLOSED' : error instanceof RequestError && Object.hasOwn(messages, error.code)
        ? error.code : 'INTERNAL_ERROR'
      return failure(code)
    } finally { if (write) this.writing = false }
  }
  /**
   * @brief Gọi một API kho cố định sau khi kiểm tra payload.
   * @param action Tên thao tác được phép gửi theo giao thức.
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Promise kết quả IPC đúng action.
   */
  call<A extends BankMethodAction>(action: A, input: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    // Bước 1: Từ chối payload sai trước khi gửi.
    if (!requestChecks[action](input)) return Promise.resolve(failure('INVALID_PAYLOAD'))
    // Bước 2: Dùng luồng kiểm tra admin và bật khóa với action thay đổi dữ liệu.
    return this.run(writes.has(action), send => send(action, input))
  }
  /**
   * @brief Yêu cầu hủy upload hiện tại trước khi bước hoàn tất bắt đầu.
   * @return Kết quả IPC đã đánh dấu hủy hoặc lỗi quyền/trạng thái.
   */
  cancelUpload(): IpcResult<Record<string, never>> {
    // Bước 1: Kiểm tra kết nối, đăng nhập, admin và upload còn được phép hủy.
    if (this.disposed || this.network.state !== 'connected') return failure('CONNECTION_CLOSED')
    if (this.auth.getAuthState().status !== 'authenticated') return failure('AUTH_REQUIRED')
    if (this.auth.getAuthState().user?.role !== 'admin') return failure('FORBIDDEN')
    if (!this.upload || this.upload.finishing) return failure('INVALID_STATE')
    // Bước 2: Đánh dấu cancelled để vòng upload dừng và thử ABORT ở cùng phiên.
    this.upload.cancelled = true
    return { ok: true, data: {} }
  }
  /**
   * @brief Tải media lên theo BEGIN/CHUNK/FINISH và kiểm tra metadata trả về.
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Promise metadata media hoặc lỗi; không tự phát lại yêu cầu ghi khi mất phản hồi.
   */
  async uploadAsset(input: unknown): Promise<IpcResult<AssetMetadata>> {
    // Bước 1: Kiểm tra bytes, loại media, giới hạn tệp, admin và không có upload/ghi khác.
    if (!record(input) || !(input.bytes instanceof Uint8Array) || !input.bytes.byteLength
      || (input.kind !== 'image' && input.kind !== 'audio') || typeof input.media_type !== 'string') return failure('INVALID_PAYLOAD')
    if (input.bytes.byteLength > DEFAULT_BANK_MAX_FILE_BYTES) return failure('PAYLOAD_TOO_LARGE')
    if (this.disposed || this.network.state !== 'connected') return failure('CONNECTION_CLOSED')
    if (this.auth.getAuthState().status !== 'authenticated') return failure('AUTH_REQUIRED')
    if (this.auth.getAuthState().user?.role !== 'admin') return failure('FORBIDDEN')
    if (this.upload || this.writing) return failure('INVALID_STATE')
    // Bước 2: Sao chép bytes, kiểm tra payload BEGIN và giữ trạng thái upload riêng.
    const bytes = Buffer.from(input.bytes), kind = input.kind, media_type = input.media_type
    if (!requestChecks.BANK_UPLOAD_BEGIN({ kind, media_type, byte_size: bytes.length })) return failure('INVALID_PAYLOAD')
    const state = { id: undefined as string | undefined, cancelled: false, finishing: false }
    this.upload = state
    // Bước 3: Chạy trong khóa ghi với kiểm tra hủy/phiên còn hiện hành.
    try { return await this.run(true, async (send, current) => {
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
        if (current()) for (const listener of this.progress) { try { listener({ sent, total: bytes.length, phase }) } catch {} }
      }
      try {
        check()
        // Bước 4: Mở upload, giữ upload_id nội bộ và xác nhận offset đầu bằng không.
        const begin = await send('BANK_UPLOAD_BEGIN', { kind, media_type, byte_size: bytes.length })
        state.id = begin.upload_id
        if (begin.next_offset !== 0 || begin.byte_size !== bytes.length) throw new RequestError('INTERNAL_ERROR', '')
        notify(0, 'uploading')
        // Bước 5: Gửi lần lượt chunk tối đa 49152 byte; đối chiếu offset và phát tiến độ.
        for (let offset = 0; offset < bytes.length;) {
          check()
          const chunk = bytes.subarray(offset, offset + 49152)
          const next: ResponsePayloads['BANK_UPLOAD_CHUNK'] = await send('BANK_UPLOAD_CHUNK', { upload_id: state.id, offset, data_base64: chunk.toString('base64') })
          if (next.upload_id !== state.id || next.byte_size !== bytes.length || next.next_offset !== offset + chunk.length)
            throw new RequestError('INTERNAL_ERROR', '')
          offset = next.next_offset; notify(offset, 'uploading')
        }
        // Bước 6: Khóa hủy khi FINISH; đối chiếu kích thước, loại và SHA-256 của kết quả.
        check(); state.finishing = true; notify(bytes.length, 'finishing')
        const { asset } = await send('BANK_UPLOAD_FINISH', { upload_id: state.id })
        if (asset.byte_size !== bytes.length || asset.kind !== kind || asset.sha256 !== createHash('sha256').update(bytes).digest('hex'))
          throw new RequestError('OUTCOME_UNKNOWN', '')
        return asset
      } catch (error) {
        // Never replay BEGIN/CHUNK/FINISH; only best-effort cleanup on the same live identity.
        // Bước 7: Khi lỗi, chỉ thử ABORT trên cùng phiên; không phát lại BEGIN/CHUNK/FINISH.
        if (state.id && current()) { try { await send('BANK_UPLOAD_ABORT', { upload_id: state.id }) } catch {} }
        throw error
      }
    }) } finally { if (this.upload === state) this.upload = null }
  }
  /**
   * @brief Đọc metadata rồi tải media kho theo chunk để xem trước.
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Promise chứa metadata và Uint8Array sau khi kiểm tra toàn bộ dữ liệu.
   */
  async previewAsset(input: unknown): Promise<IpcResult<{ metadata: AssetMetadata; bytes: Uint8Array }>> {
    // Bước 1: Kiểm tra asset_id và chặn nhiều preview đồng thời.
    if (!record(input) || typeof input.asset_id !== 'string' || !input.asset_id || this.previewing) return failure('INVALID_PAYLOAD')
    const id = input.asset_id
    this.previewing = true
    // Bước 2: Dùng luồng xác thực admin, giải phóng cờ preview khi kết thúc.
    try { return await this.run(false, async send => {
      let metadata: AssetMetadata | undefined
      // Bước 3: Duyệt trang metadata đến đúng asset; dừng khi hết danh sách hoặc phân trang sai.
      for (let offset = 0; !metadata;) {
        const page = await send('BANK_LIST_ASSETS', { limit: 100, offset })
        metadata = page.items.find(item => item.id === id)
        if (metadata || !page.has_more) break
        if (!page.items.length || page.offset !== offset) throw new RequestError('INTERNAL_ERROR', '')
        offset += page.items.length
      }
      if (!metadata) throw new RequestError('ASSET_NOT_FOUND', '')
      if (metadata.byte_size > DEFAULT_BANK_MAX_FILE_BYTES) throw new RequestError('PAYLOAD_TOO_LARGE', '')
      // Bước 4: Giới hạn kích thước, cấp bộ đệm và ghép chunk sau khi kiểm tra ID/offset/base64/EOF.
      const bytes = Buffer.alloc(metadata.byte_size)
      for (let offset = 0; offset < bytes.length;) {
        const chunk = await send('BANK_GET_ASSET_CHUNK', { asset_id: id, offset, length: 49152 })
        const data = Buffer.from(chunk.data_base64, 'base64')
        if (chunk.asset_id !== id || chunk.offset !== offset || chunk.byte_size !== bytes.length || !data.length
          || data.length > 49152 || offset + data.length > bytes.length || data.toString('base64') !== chunk.data_base64
          || chunk.eof !== (offset + data.length === bytes.length)) throw new RequestError('INTERNAL_ERROR', '')
        data.copy(bytes, offset); offset += data.length
      }
      // Bước 5: So sánh SHA-256 rồi mới trả bytes và metadata cho Renderer.
      if (createHash('sha256').update(bytes).digest('hex') !== metadata.sha256) throw new RequestError('INTERNAL_ERROR', '')
      return { metadata, bytes: new Uint8Array(bytes) }
    }) } finally { this.previewing = false }
  }
  /**
   * @brief Vô hiệu hóa thao tác kho và báo vòng upload dừng.
   */
  dispose(): void {
    // Bước 1: Đánh dấu đã đóng, tăng epoch và gỡ theo dõi tài khoản.
    this.disposed = true; ++this.epoch; this.unsubscribe();
    // Bước 2: Xóa listener tiến độ và đánh dấu hủy upload đang có.
    this.progress.clear(); if (this.upload) this.upload.cancelled = true
  }
}
