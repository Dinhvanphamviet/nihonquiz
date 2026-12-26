/**
 * @file history-controller.ts
 * @brief Đọc lượt thi và lịch sử cá nhân, loại dữ liệu trả về thuộc phiên cũ.
 */
import type { AuthController } from '../auth/auth-controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request-broker'
import { requestChecks } from '../network/wire-validation'
import type { IpcResult } from '../../shared/ipc'
import type { RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { HISTORY_METHODS } from '../../shared/channels'

export type HistoryAction = typeof HISTORY_METHODS[keyof typeof HISTORY_METHODS]
const messages: Record<string, string> = {
  AUTH_REQUIRED: 'Vui lòng đăng nhập để xem các lượt thi và lịch sử của bạn.',
  INVALID_SESSION: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  CONNECTION_CLOSED: 'Kết nối đã thay đổi. Vui lòng kết nối lại rồi tải lại dữ liệu.',
  INVALID_PAYLOAD: 'Vui lòng kiểm tra lại bộ lọc và phân trang.',
  FORBIDDEN: 'Bạn không có quyền đọc dữ liệu này.',
  SERVER_BUSY: 'Máy chủ đang bận. Vui lòng thử lại sau.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng tải lại dữ liệu.',
  REQUEST_LIMIT: 'Có quá nhiều yêu cầu. Vui lòng chờ một chút rồi thử lại.',
  PAYLOAD_TOO_LARGE: 'Trang dữ liệu quá lớn. Vui lòng giảm số mục mỗi trang.',
  INTERNAL_ERROR: 'Chưa thể tải dữ liệu lượt thi hoặc lịch sử. Vui lòng thử lại.',
}

export class HistoryController {
  private epoch = 0
  private disposed = false
  private readonly unsubscribe: () => void
  /**
   * @brief Theo dõi thay đổi tài khoản cho các yêu cầu lịch sử.
   * @param network TCP client dùng chung do Main khởi tạo.
   * @param auth Controller quản lý trạng thái đăng nhập.
   */
  constructor(private readonly network: TcpClient, private readonly auth: AuthController) {
    // Bước 1: Tăng epoch khi auth đổi để loại dữ liệu lịch sử trả về trễ.
    this.unsubscribe = auth.onAuthState(() => { ++this.epoch })
  }
  /**
   * @brief Đọc lịch sử hoặc lượt thi qua API đã giới hạn.
   *
   * @par Luồng Client → Server — getHistory() → sendHistoryRequest() → GET_HISTORY → handle_get_history() → service_get_history() → repo_get_history_tx()
   * @par Luồng Client → Server — listMyExams() → sendHistoryRequest() → LIST_MY_EXAMS → handle_list_my_exams() → service_list_my_exams() → repo_list_my_exams_tx()
   *
   * Hai handler dùng handle_page(). Hai service dùng list_personal() và read_page() để chọn truy vấn
   * phân trang.
   *
   * @param action Tên thao tác được phép gửi theo giao thức.
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Promise kết quả IPC; từ chối dữ liệu trả về sau khi phiên/kết nối thay đổi.
   */
  async sendHistoryRequest<A extends HistoryAction>(action: A, input: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    // Bước 1: Chụp generation/epoch và tạo hàm kiểm tra ngữ cảnh.
    const generation = this.network.connectionGeneration, epoch = this.epoch
    /**
     * @brief Kiểm tra yêu cầu lịch sử vẫn thuộc phiên đăng nhập hiện tại.
     * @return true khi controller chưa đóng, epoch/generation khớp và còn authenticated.
     */
    const current = () => /* Bước 1: Kiểm tra yêu cầu lịch sử vẫn thuộc phiên đăng nhập hiện tại. */ !this.disposed && epoch === this.epoch && generation === this.network.connectionGeneration
      && this.auth.getAuthState().status === 'authenticated'
    /**
     * @brief Tạo kết quả IPC lỗi cho yêu cầu lịch sử.
     * @param code Mã lỗi cố định dùng phân loại ở tầng gọi.
     * @return Kết quả ok=false theo bảng thông báo lịch sử.
     */
    const fail = (code: string): IpcResult<never> => /* Bước 1: Tạo kết quả IPC lỗi cho yêu cầu lịch sử. */ ({ ok: false, error: { code, message: messages[code], details: {} } })
    // Bước 2: Kiểm tra controller, kết nối, đăng nhập và payload.
    if (this.disposed || this.network.state !== 'connected') return fail('CONNECTION_CLOSED')
    if (this.auth.getAuthState().status !== 'authenticated') return fail('AUTH_REQUIRED')
    if (!requestChecks[action](input)) return fail('INVALID_PAYLOAD')
    try {
      // Bước 3: Gửi request, chỉ trả dữ liệu nếu current vẫn đúng.
      const data = await this.network.sendRequest(action, input)
      return current() ? { ok: true, data } : fail('CONNECTION_CLOSED')
    } catch (error) {
      // Bước 4: Bỏ lỗi thuộc ngữ cảnh cũ; chuyển lỗi phiên cho AuthController và chuẩn hóa thông báo.
      // Bỏ lỗi đến từ phiên cũ trước khi báo cho auth để không đăng xuất nhầm người đang dùng máy.
      if (!current()) return fail('CONNECTION_CLOSED')
      this.auth.handleAuthenticatedRequestFailure(error, generation)
      const code = error instanceof RequestError && Object.hasOwn(messages, error.code) ? error.code : 'INTERNAL_ERROR'
      return fail(code)
    }
  }
  /**
   * @brief Ngừng đọc lịch sử và gỡ theo dõi auth.
   */
  dispose(): void {
    // Bước 1: Đánh dấu đã dọn và tăng epoch để vô hiệu hóa phản hồi đang chờ.
    this.disposed = true; ++this.epoch;
    // Bước 2: Gỡ listener trạng thái tài khoản.
    this.unsubscribe()
  }
}
