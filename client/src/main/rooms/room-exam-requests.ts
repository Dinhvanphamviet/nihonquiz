/**
 * @file room-exam-requests.ts
 * @brief Kiểm tra phiên và giữ chung một khóa ghi cho cả phòng và bài thi.
 */
import type { AuthController } from '../auth/auth-controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request-broker'
import { requestChecks } from '../network/wire-validation'
import type { IpcResult } from '../../shared/ipc'
import type { RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import type { RoomAction } from './rooms-controller'
import type { ExamAction } from '../exam/exam-controller'

type RoomExamAction = RoomAction | ExamAction | 'GET_ASSET'
const examWrites = new Set<RoomExamAction>(['START_PRACTICE', 'UPDATE_ANSWER', 'CLEAR_ANSWER', 'SUBMIT_EXAM'])
const writes = new Set<RoomExamAction>(['CREATE_ROOM', 'JOIN_ROOM', 'LEAVE_ROOM', 'START_ROOM', 'CLOSE_ROOM', ...examWrites])
export const roomExamMessages: Record<string, string> = {
  ASSET_NOT_FOUND: 'Không tìm thấy tệp của đề thi.',
  EXAM_NOT_STARTED: 'Bài thi chưa bắt đầu.',
  EXAM_EXPIRED: 'Bài thi đã hết giờ.',
  EXAM_CLOSED: 'Bài thi đã đóng.',
  ATTEMPT_SUBMITTED: 'Bạn đã nộp bài.',
  SECTION_NOT_ACTIVE: 'Phần thi đã thay đổi. Vui lòng tải lại.',
  ANSWERS_CHANGED: 'Đáp án đã thay đổi. Vui lòng tải lại.',
  RESULTS_NOT_READY: 'Phòng chưa công bố kết quả.',
  QUESTION_NOT_FOUND: 'Không tìm thấy câu hỏi.',
  INVALID_OPTION: 'Lựa chọn không hợp lệ.',
  AUTH_REQUIRED: 'Vui lòng đăng nhập để tiếp tục.', INVALID_SESSION: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  CONNECTION_CLOSED: 'Kết nối đã thay đổi. Vui lòng chờ kết nối lại rồi tải lại phòng.',
  INVALID_PAYLOAD: 'Vui lòng kiểm tra lại cấu hình hoặc mã phòng.',
  PROTOCOL_ERROR: 'Dữ liệu đề thi không hợp lệ. Vui lòng kết nối lại rồi tải lại bài.',
  FORBIDDEN: 'Bạn không có quyền mở hoặc thực hiện thao tác này trong phòng.',
  ROOM_NOT_FOUND: 'Không tìm thấy phòng thi. Vui lòng kiểm tra lại mã phòng.',
  ROOM_NOT_WAITING: 'Phòng đã bắt đầu hoặc kết thúc. Không thể tham gia, rời hoặc bắt đầu lại phòng.',
  ROOM_NOT_STARTED: 'Phòng chưa bắt đầu nên chưa thể kết thúc phòng.',
  EXAM_NOT_FOUND: 'Không tìm thấy bài thi.', INVALID_STATE: 'Phòng đã thay đổi trạng thái. Vui lòng tải lại.',
  INSUFFICIENT_QUESTIONS: 'Kho câu hỏi chưa đủ cho cấu hình này. Hãy giảm số lượng hoặc đổi bộ lọc.',
  PAYLOAD_TOO_LARGE: 'Cấu hình hoặc nội dung đề quá lớn. Hãy giảm số lượng câu hỏi.',
  SERVER_BUSY: 'Máy chủ đang bận. Vui lòng thử lại sau.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng tải lại.',
  REQUEST_LIMIT: 'Có quá nhiều yêu cầu. Vui lòng chờ một chút rồi thử lại.',
  INVALID_OPERATION: 'Đang xử lý thao tác phòng. Vui lòng chờ.',
  INTERNAL_ERROR: 'Không thể hoàn tất yêu cầu. Vui lòng thử lại.',
  OUTCOME_UNKNOWN: 'Chưa xác nhận được kết quả. Hãy kết nối lại và kiểm tra phòng trước khi thao tác lại.',
}

export class RoomExamRequests {
  private epoch = 0
  private writePending = false
  private readonly unsubscribe: () => void
  /**
   * @brief Gắn các yêu cầu phòng/bài thi với epoch tài khoản.
   * @param network TCP client dùng chung do Main khởi tạo.
   * @param auth Controller quản lý trạng thái đăng nhập.
   */
  constructor(readonly network: TcpClient, readonly auth: AuthController) {
    // Bước 1: Tăng epoch khi auth đổi để không dùng phản hồi của tài khoản trước.
    this.unsubscribe = auth.onAuthState(() => { ++this.epoch })
  }

  get accountEpoch(): number { return this.epoch }

  /**
   * @brief Tích hợp API phòng và lõi thi với kiểm tra client, không thay nghiệp vụ server.
   *
   * @par Liên kết nghiệp vụ
   * sendRoomRequest(), sendExamRequest() và downloadAsset() dùng chung hàm này để kiểm tra phiên và khóa
   * ghi.
   * Xem sơ đồ từng action trong rooms-controller.ts, exam-controller.ts và asset-downloader.ts.
   *
   * @param action Tên thao tác được phép gửi theo giao thức.
   * @param payload Payload tương ứng với action hoặc event.
   * @return Promise kết quả IPC; thao tác ghi mất xác nhận có thể trả OUTCOME_UNKNOWN.
   */
  async send<A extends RoomExamAction>(action: A, payload: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    // Bước 1: Chụp ngữ cảnh rồi kiểm tra đăng nhập, transport và schema payload.
    const generation = this.network.connectionGeneration, epoch = this.epoch
    /**
     * @brief Tạo lỗi IPC cho thao tác phòng hoặc bài thi.
     * @param code Mã lỗi cố định dùng phân loại ở tầng gọi.
     * @return Kết quả ok=false từ bảng thông báo phòng.
     */
    const fail = (code: string): IpcResult<never> => /* Bước 1: Tạo lỗi IPC cho thao tác phòng hoặc bài thi. */ ({ ok: false, error: { code, message: roomExamMessages[code], details: {} } })
    if (this.auth.getAuthState().status !== 'authenticated') return fail('AUTH_REQUIRED')
    if (this.network.state !== 'connected') return fail('CONNECTION_CLOSED')
    if (!requestChecks[action](payload)) return fail('INVALID_PAYLOAD')
    // Bước 2: Chặn các thao tác ghi chồng nhau và giữ khóa khi bắt đầu.
    const writing = writes.has(action)
    // Phòng và bài thi dùng chung khóa ghi, nên lệnh thứ hai bị từ chối trước khi gửi.
    if (writing && this.writePending) return fail('INVALID_OPERATION')
    if (writing) this.writePending = true
    try {
      // Bước 3: Gửi action; chỉ nhận dữ liệu khi epoch/generation vẫn khớp.
      const data = await this.network.sendRequest(action, payload)
      if (generation !== this.network.connectionGeneration || epoch !== this.epoch
        || this.auth.getAuthState().status !== 'authenticated') return fail(writing ? 'OUTCOME_UNKNOWN' : 'CONNECTION_CLOSED')
      if (action === 'GET_EXAM_SECTION') {
        const review = (payload as RequestPayloads['GET_EXAM_SECTION']).review === true
        const page = data as ResponsePayloads['GET_EXAM_SECTION']
        // Cùng DTO câu đơn, nhưng đáp án chỉ xuất hiện khi xem lại. Không chuyển response sai chế độ ra renderer.
        if (page.items.some(item => review ? item.correct_option_position === undefined
          : item.correct_option_position !== undefined || item.explanation !== undefined)) return fail('PROTOCOL_ERROR')
      }
      return { ok: true, data }
    } catch (error) {
      // Không dùng phản hồi của phiên cũ. Với lệnh ghi, client chưa thể kết luận server đã thực hiện hay chưa.
      if (epoch !== this.epoch || generation !== this.network.connectionGeneration)
        return fail(writing ? 'OUTCOME_UNKNOWN' : 'CONNECTION_CLOSED')
      // Bước 4: Với ghi bài thi chưa rõ kết quả, đóng transport cũ để đọc đối chiếu sau khi khôi phục.
      if (examWrites.has(action) && error instanceof RequestError && error.outcomeUnknown) {
        // Đóng kết nối cũ trước khi kiểm tra lại kết quả. Phiên được khôi phục trên socket mới,
        // rồi client đọc trạng thái để biết kết quả mà không gửi lại yêu cầu ghi.
        this.network.handleTransportFailure(new RequestError('REQUEST_TIMEOUT', 'Exam write outcome unknown'))
        return fail('OUTCOME_UNKNOWN')
      }
      // Bước 5: Chuyển lỗi phiên cho auth, chuẩn hóa lỗi và gỡ khóa ghi trong finally.
      this.auth.handleAuthenticatedRequestFailure(error, generation)
      const code = error instanceof RequestError && error.outcomeUnknown && writing ? 'OUTCOME_UNKNOWN'
        : error instanceof RequestError && Object.hasOwn(roomExamMessages, error.code) ? error.code : 'INTERNAL_ERROR'
      return fail(code)
    } finally { if (writing) this.writePending = false }
  }

  /**
   * @brief Vô hiệu hóa phản hồi phòng cũ và gỡ listener auth.
   */
  dispose(): void {
    // Bước 1: Tăng epoch để các tác vụ đang chờ không còn hợp lệ.
    ++this.epoch;
    // Bước 2: Gỡ theo dõi thay đổi tài khoản.
    this.unsubscribe()
  }
}
