/**
 * @file bank-controller.ts
 * @brief Gọi API quản trị kho và truyền media theo chunk từ Electron Main.
 */
import { uploadBankMedia, previewBankMedia, type UploadState, type BankSender } from './bank-media'
import type { AuthController } from '../auth/auth-controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request-broker'
import { requestChecks, record } from '../network/wire-validation'
import type { IpcResult, BankUploadProgress } from '../../shared/ipc'
import type { AssetMetadata } from '../../shared/models'
import type { BankAction, RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { DEFAULT_BANK_MAX_FILE_BYTES } from '../../shared/protocol'
import { BANK_METHODS } from '../../shared/channels'
export type BankMethodAction = typeof BANK_METHODS[keyof typeof BANK_METHODS]
const writes = new Set<BankAction>(['BANK_CREATE_QUESTION', 'BANK_UPDATE_QUESTION', 'BANK_SET_QUESTION_ACTIVE'])
const messages: Record<string, string> = {
  AUTH_REQUIRED: 'Vui lòng đăng nhập lại.', INVALID_SESSION: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  FORBIDDEN: 'Chỉ quản trị viên được quản lý kho câu hỏi.', CONNECTION_CLOSED: 'Kết nối đã thay đổi. Hãy kết nối lại rồi tải lại kho.',
  INVALID_PAYLOAD: 'Thông tin chưa hợp lệ. Hãy kiểm tra nội dung, lựa chọn, chủ đề và các mã tham chiếu.',
  QUESTION_NOT_FOUND: 'Câu hỏi không còn tồn tại. Hãy tải lại danh sách.', ASSET_NOT_FOUND: 'Không tìm thấy tệp media.',
  INVALID_STATE: 'Thao tác không còn phù hợp. Hãy tải lại dữ liệu trước khi thử lại.',
  SERVER_BUSY: 'Máy chủ đang bận. Vui lòng thử lại sau.', REQUEST_LIMIT: 'Có nhiều yêu cầu đang chờ. Vui lòng chờ một chút.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng tải lại dữ liệu.',
  PAYLOAD_TOO_LARGE: 'Dữ liệu quá lớn. Tệp tải lên hoặc xem trước tối đa 100 MB; nội dung câu hỏi cũng cần nằm trong giới hạn máy chủ.',
  OUTCOME_UNKNOWN: 'Chưa xác nhận được kết quả. Hãy tải lại kho và kiểm tra trước khi thực hiện lại.',
  UPLOAD_CANCELLED: 'Đã hủy tải tệp lên.', INTERNAL_ERROR: 'Chưa thể hoàn tất thao tác với kho. Vui lòng thử lại.',
}
/**
 * @brief Tạo kết quả IPC lỗi cho thao tác quản trị kho.
 * @param code Mã lỗi cố định dùng phân loại ở tầng gọi.
 * @return Kết quả ok=false với mã và thông báo an toàn.
 */
const failure = (code: string): IpcResult<never> => /* Bước 1: Tạo kết quả IPC lỗi cho thao tác quản trị kho. */ ({ ok: false, error: { code, message: messages[code] ?? messages.INTERNAL_ERROR, details: {} } })

/** Các API quản trị cố định. Token, ID tải lên, đường dẫn tệp và kết nối gốc nằm trong Main. */
export class BankController {
  private epoch = 0
  private disposed = false
  private writing = false
  private previewing = false
  private upload: UploadState | null = null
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
  private async run<T>(write: boolean, operation: (send: BankSender, current: () => boolean) => Promise<T>): Promise<IpcResult<T>> {
    // Bước 1: Kiểm tra transport, đăng nhập, vai trò admin và khóa ghi.
    if (this.disposed || this.network.state !== 'connected') return failure('CONNECTION_CLOSED')
    const state = this.auth.getAuthState()
    if (state.status !== 'authenticated') return failure('AUTH_REQUIRED')
    if (state.user?.role !== 'admin') return failure('FORBIDDEN')
    // Chỉ cho phép một thao tác ghi để không sửa câu hỏi trong khi đang tải media.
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
    const send: BankSender = async (action, input) => {
      // Bước 1: Ngăn gửi trên ngữ cảnh cũ, đánh dấu đã bắt đầu gửi.
      // Nếu chưa gửi gì thì chỉ báo mất kết nối. Nếu đã gửi lệnh ghi, kết quả có thể chưa xác định.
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
      // Không để lỗi của socket cũ làm mất phiên hiện tại. Lệnh ghi đã gửi có thể đã được server áp dụng.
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
   *
   * @par Luồng Client → Server — listBankTopics() → sendBankRequest() → BANK_LIST_TOPICS → handle_bank_list_topics() → service_bank_list_topics() → repo_bank_list_topics_tx()
   * @par Luồng Client → Server — getBankTypeCatalog() → sendBankRequest() → BANK_GET_TYPE_CATALOG → handle_bank_get_type_catalog() → service_bank_get_type_catalog() → repo_bank_get_type_catalog_tx()
   * @par Luồng Client → Server — listBankQuestions() → sendBankRequest() → BANK_LIST_QUESTIONS → handle_bank_list_questions() → service_bank_list_questions() → repo_bank_list_questions_tx()
   * @par Luồng Client → Server — getBankQuestion() → sendBankRequest() → BANK_GET_QUESTION → handle_bank_get_question() → service_bank_get_question() → repo_bank_get_question_tx()
   * @par Luồng Client → Server — createBankQuestion() → sendBankRequest() → BANK_CREATE_QUESTION → handle_bank_create_question() → service_bank_create_question() → repo_bank_create_question_tx()
   * @par Luồng Client → Server — updateBankQuestion() → sendBankRequest() → BANK_UPDATE_QUESTION → handle_bank_update_question() → service_bank_update_question() → repo_bank_update_question_tx()
   * @par Luồng Client → Server — setBankQuestionActive() → sendBankRequest() → BANK_SET_QUESTION_ACTIVE → handle_bank_set_question_active() → service_bank_set_question_active() → repo_bank_set_question_active_tx() → repo_bank_get_question_summary_tx()
   * @par Luồng Client → Server — listBankAssets() → sendBankRequest() → BANK_LIST_ASSETS → handle_bank_list_assets() → service_bank_list_assets() → repo_bank_list_assets_tx()
   *
   * Khi tạo hoặc sửa câu hỏi, cả bank_handler.c và bank_service.c đều có hàm nội bộ write_question().
   * Sau khi ghi, service đọc lại câu hỏi bằng repo_bank_get_question_tx().
   *
   * @param action Tên thao tác được phép gửi theo giao thức.
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Promise kết quả IPC đúng action.
   */
  sendBankRequest<A extends BankMethodAction>(action: A, input: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    // Bước 1: Từ chối payload sai trước khi gửi.
    if (!requestChecks[action](input)) return Promise.resolve(failure('INVALID_PAYLOAD'))
    // Bước 2: Dùng luồng kiểm tra admin và bật khóa với action thay đổi dữ liệu.
    return this.run(writes.has(action), send => send(action, input))
  }
  /**
   * @brief Yêu cầu hủy upload hiện tại trước khi bước hoàn tất bắt đầu.
   *
   * @par Liên kết nghiệp vụ
   * cancelBankUpload() → cancelUpload() chỉ đặt cờ hủy. uploadBankMedia() gửi BANK_UPLOAD_ABORT khi đủ điều kiện.
   *
   * @return Kết quả IPC đã đánh dấu hủy hoặc lỗi quyền/trạng thái.
   */
  cancelUpload(): IpcResult<Record<string, never>> {
    // Bước 1: Kiểm tra kết nối, đăng nhập, admin và upload còn được phép hủy.
    if (this.disposed || this.network.state !== 'connected') return failure('CONNECTION_CLOSED')
    if (this.auth.getAuthState().status !== 'authenticated') return failure('AUTH_REQUIRED')
    if (this.auth.getAuthState().user?.role !== 'admin') return failure('FORBIDDEN')
    // Không hủy sau khi bắt đầu FINISH vì server có thể đã công bố tệp.
    if (!this.upload || this.upload.finishing) return failure('INVALID_STATE')
    // Bước 2: Đánh dấu cancelled để vòng upload dừng và thử ABORT ở cùng phiên.
    this.upload.cancelled = true
    return { ok: true, data: {} }
  }
  /**
   * @brief Tải media lên theo BEGIN/CHUNK/FINISH và kiểm tra metadata trả về.
   *
   * @par Liên kết nghiệp vụ
   * uploadBankAsset() → uploadAsset() → uploadBankMedia() trong bank-media.ts. Xem các bước BEGIN, CHUNK, FINISH và ABORT tại đó.
   *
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
    try {
      return await this.run(true, (send, current) =>
        uploadBankMedia(send, current, state, bytes, kind, media_type, this.progress))
    } finally { if (this.upload === state) this.upload = null }
  }
  /**
   * @brief Đọc metadata rồi tải media kho theo chunk để xem trước.
   *
   * @par Liên kết nghiệp vụ
   * previewBankAsset() → previewAsset() → previewBankMedia() trong bank-media.ts. Xem luồng đọc danh sách và tải từng phần tại đó.
   *
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Promise chứa metadata và Uint8Array sau khi kiểm tra toàn bộ dữ liệu.
   */
  async previewAsset(input: unknown): Promise<IpcResult<{ metadata: AssetMetadata; bytes: Uint8Array }>> {
    // Bước 1: Kiểm tra asset_id và chặn nhiều preview đồng thời.
    // Chặn xem trước đồng thời để không cấp nhiều bộ đệm cho các tệp lớn.
    if (!record(input) || typeof input.asset_id !== 'string' || !input.asset_id || this.previewing) return failure('INVALID_PAYLOAD')
    const id = input.asset_id
    this.previewing = true
    // Bước 2: Dùng luồng xác thực admin, giải phóng cờ preview khi kết thúc.
    try {
      return await this.run(false, send => previewBankMedia(send, id))
    } finally { this.previewing = false }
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
