/**
 * @file request-broker.ts
 * @brief Ghép request/response, quản lý timeout và kết quả chưa xác định.
 */
import { performance } from 'node:perf_hooks'
import { randomUUID } from 'node:crypto'
import type { AppError } from '../../shared/errors'
import { PROTOCOL_VERSION, REQUEST_TIMEOUT_MS } from '../../shared/protocol'
import type { Action, RequestMessage, RequestPayloads, ResponseMessage, ResponsePayloads } from '../../shared/protocol'
import { encodeFrame, ProtocolError } from './protocol-codec'

export const MAX_TRACKED_REQUESTS = 256

export interface RequestMetadata { requestId: string; action: Action; generation: number }

export class RequestError extends Error {
  /**
   * @brief Tạo lỗi request kèm dấu kết quả chưa xác định và metadata đối chiếu.
   * @param code Mã lỗi cố định dùng phân loại ở tầng gọi.
   * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
   * @param outcomeUnknown true khi chưa xác nhận được kết quả của yêu cầu đã giao cho socket.
   * @param request Metadata yêu cầu liên quan đến lỗi, nếu có.
   * @param details Chi tiết lỗi có cấu trúc được giao thức cho phép.
   */
  constructor(
    readonly code: string,
    message: string,
    readonly outcomeUnknown = false,
    readonly request?: Readonly<RequestMetadata>,
    readonly details: AppError['details'] = {},
  ) {
    // Bước 1: Khởi tạo Error và lưu các tham số code, outcomeUnknown, request, details qua parameter properties.
    super(message)
    // Bước 2: Đặt tên loại lỗi để tầng gọi phân biệt với lỗi thông thường.
    this.name = 'RequestError'
  }
}

interface PendingRequest {
  metadata: RequestMetadata
  deadline: number
  sent: boolean
  resolve: (payload: unknown) => void
  reject: (error: RequestError) => void
}

export class RequestBroker {
  private readonly prefix = randomUUID().replaceAll('-', '')
  private sequence = 0
  private active = true
  private readonly pending = new Map<string, PendingRequest>()
  private readonly uncertain = new Map<string, RequestMetadata>()
  private readonly acknowledged = new Set<string>()
  private timer: ReturnType<typeof setTimeout> | undefined

  /**
   * @brief Gắn bộ ghép request với một thế hệ kết nối, hàm ghi và đồng hồ.
   * @param generation Thế hệ socket dùng để đối chiếu thao tác và phản hồi.
   * @param write Hàm chuyển frame và requestId vào hàng đợi transport.
   * @param now Đồng hồ đơn điệu theo mili giây để tính timeout.
   */
  constructor(
    readonly generation: number,
    private readonly write: (frame: Buffer, requestId: string) => void,
    private readonly now: () => number = () => performance.now(),
  ) {
    // Bước 1: Ghi nhận các tham số thành thuộc tính qua parameter properties; chưa thực hiện I/O.
  }

  /**
   * @brief Đóng frame và theo dõi Promise của một request mới.
   * @param action Tên thao tác được phép gửi theo giao thức.
   * @param payload Payload tương ứng với action hoặc event.
   * @return Promise payload response; bị từ chối khi dữ liệu lỗi, timeout hoặc transport hỏng.
   */
  sendRequest<A extends Action>(action: A, payload: RequestPayloads[A]): Promise<ResponsePayloads[A]> {
    // Bước 1: Kiểm tra broker còn mở, hết hạn cũ và giới hạn số request đang theo dõi.
    if (!this.active) return Promise.reject(new RequestError('CONNECTION_CLOSED', 'Connection is closed'))
    this.expirePendingRequests(this.now())
    // Request đã timeout sau khi gửi vẫn chiếm chỗ để broker nhận diện phản hồi đến muộn.
    if (this.pending.size + this.uncertain.size >= MAX_TRACKED_REQUESTS) {
      return Promise.reject(new RequestError('REQUEST_LIMIT', 'Wait for outstanding responses or open a new connection'))
    }
    // Không tăng bộ đếm quá giới hạn số nguyên chính xác vì có thể tạo trùng request_id.
    if (this.sequence === Number.MAX_SAFE_INTEGER) return Promise.reject(new RequestError('INVALID_STATE', 'Request IDs exhausted'))
    // Bước 2: Sinh ID không trùng trong broker và gắn metadata thế hệ kết nối.
    const requestId = `${this.prefix}_${(++this.sequence).toString(36)}`
    const metadata = { requestId, action, generation: this.generation }
    let frame: Buffer
    try {
      // Bước 3: Kiểm tra request và mã hóa thành frame trước khi gửi.
      frame = encodeFrame({ version: PROTOCOL_VERSION, type: 'request', request_id: requestId, action, payload } as RequestMessage)
    } catch (error) {
      // Mã hóa thất bại trước khi xếp hàng, nên chắc chắn yêu cầu chưa được gửi.
      return Promise.reject(new RequestError(error instanceof ProtocolError ? error.code : 'INVALID_PAYLOAD', 'Invalid request data', false, metadata))
    }
    // Bước 4: Đăng ký pending/deadline rồi chuyển frame cho transport; ghi nhận uncertain nếu lỗi sau khi đã đánh dấu gửi.
    return new Promise<ResponsePayloads[A]>((resolve, reject) => {
      this.pending.set(requestId, {
        metadata, deadline: this.now() + REQUEST_TIMEOUT_MS, sent: false,
        resolve: value => resolve(value as ResponsePayloads[A]), reject,
      })
      this.scheduleExpiry()
      try { this.write(frame, requestId) } catch (error) {
        // Xóa yêu cầu khỏi hàng chờ. Nếu đã giao cho socket, vẫn giữ ID để nhận diện phản hồi muộn.
        const item = this.pending.get(requestId)
        if (item) {
          this.pending.delete(requestId)
          if (item.sent) this.uncertain.set(requestId, metadata)
          reject(new RequestError(error instanceof RequestError ? error.code : 'CONNECTION_ERROR',
            'Cannot send request', item.sent, metadata))
          this.scheduleExpiry()
        }
      }
    })
  }

  /**
   * @brief Đánh dấu request ngay trước khi frame được giao cho socket.
   * @param requestId Mã yêu cầu duy nhất trong broker.
   * @return true nếu request vẫn pending và được đánh dấu; false nếu đã hết hạn.
   */
  markSent(requestId: string): boolean {
    // Bước 1: Quét timeout trước khi tìm request.
    this.expirePendingRequests(this.now())
    // Bước 2: Chỉ đánh dấu sent cho request còn pending; đây chưa phải xác nhận server đã nhận.
    const item = this.pending.get(requestId)
    if (!item) return false
    item.sent = true
    return true
  }

  /**
   * @brief Kiểm tra request còn trong tập chờ phản hồi.
   * @param requestId Mã yêu cầu duy nhất trong broker.
   * @return true nếu ID vẫn nằm trong pending.
   */
  isPending(requestId: string): boolean {
    // Bước 1: Tra cứu ID để transport loại frame không còn cần gửi.
    return this.pending.has(requestId)
  }

  /**
   * @brief Ghép response với request đã gửi và giải quyết Promise tương ứng.
   * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
   * @return settled nếu hoàn tất pending; late nếu response đến sau timeout.
   */
  handleResponse(message: ResponseMessage): 'settled' | 'late' {
    // Bước 1: Quét timeout rồi tìm metadata bằng request_id trong pending hoặc uncertain.
    this.expirePendingRequests(this.now())
    const item = this.pending.get(message.request_id)
    const metadata = item?.metadata ?? this.uncertain.get(message.request_id)
    // Bước 2: Từ chối response không khớp action, ID hoặc request chưa từng đánh dấu gửi.
    // Không thể ghép an toàn nếu ID lạ, action khác hoặc frame còn chưa gửi.
    // ID phải thuộc yêu cầu đã gửi và action phải khớp để tránh trao phản hồi cho nhầm Promise.
    if (!this.active || !metadata || metadata.action !== message.action || (item && !item.sent)) {
      throw new ProtocolError('Response does not match a sent request')
    }
    // Bước 3: Với response muộn, dọn metadata uncertain và trả late mà không hồi sinh Promise cũ.
    // Phản hồi đến sau timeout không được hoàn thành Promise lần thứ hai.
    if (!item) {
      this.uncertain.delete(message.request_id)
      this.acknowledged.delete(message.request_id)
      return 'late'
    }
    // Bước 4: Bỏ pending, cập nhật timer rồi resolve payload hoặc reject lỗi server.
    this.pending.delete(message.request_id)
    this.scheduleExpiry()
    if (message.ok) item.resolve(message.payload)
    else item.reject(new RequestError(message.error.code, message.error.message, false, metadata, message.error.details))
    return 'settled'
  }

  /**
   * @brief Từ chối các request đã vượt deadline.
   * @param now Thời điểm đồng hồ đơn điệu tính bằng mili giây.
   */
  expirePendingRequests(now: number): void {
    // Bước 1: Xóa request quá hạn; chỉ đưa vào uncertain nếu đã giao cho socket, rồi reject kèm outcomeUnknown phù hợp.
    for (const [requestId, item] of this.pending) {
      if (item.deadline > now) continue
      this.pending.delete(requestId)
      // Đã gửi thì có thể server đã xử lý. Yêu cầu còn trong hàng đợi có thể bỏ hẳn khi hết hạn.
      if (item.sent) this.uncertain.set(requestId, item.metadata)
      item.reject(new RequestError('REQUEST_TIMEOUT', item.sent ? 'Request outcome is unknown' : 'Request expired before sending',
        item.sent, item.metadata))
    }
    // Bước 2: Lập lại timer cho deadline còn gần nhất.
    this.scheduleExpiry()
  }

  /**
   * @brief Đọc các yêu cầu đã gửi nhưng chưa xác định kết quả và chưa được đối chiếu.
   * @return Các bản sao metadata chưa được acknowledge.
   */
  getUncertainRequests(): Readonly<RequestMetadata>[] {
    // Bước 1: Lọc mục đã acknowledge và sao chép metadata để bên gọi không sửa kho nội bộ.
    return [...this.uncertain.values()].filter(item => !this.acknowledged.has(item.requestId)).map(item => ({ ...item }))
  }

  /**
   * @brief Đánh dấu các kết quả chưa rõ đã được tầng tính năng đối chiếu.
   * @param requests Metadata các yêu cầu chưa rõ kết quả đã được đối chiếu.
   */
  acknowledgeUncertainRequests(requests: readonly Readonly<RequestMetadata>[]): void {
    // Bước 1: Chỉ acknowledge metadata khớp generation, requestId và action đang giữ.
    for (const request of requests) {
      if (request.generation === this.generation && this.uncertain.get(request.requestId)?.action === request.action) {
        this.acknowledged.add(request.requestId)
      }
    }
  }

  /**
   * @brief Đóng broker, từ chối pending và trả lịch sử kết quả chưa xác định.
   * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
   * @return Metadata uncertain chưa được acknowledge để transport giữ lại.
   */
  close(error: RequestError): Readonly<RequestMetadata>[] {
    // Bước 1: Ngừng nhận request mới và hủy timer hết hạn.
    this.active = false
    if (this.timer) clearTimeout(this.timer)
    this.timer = undefined
    // Bước 2: Từ chối từng pending; giữ metadata uncertain cho request đã đánh dấu gửi.
    for (const [requestId, item] of this.pending) {
      // Mất kết nối không hủy được thao tác trên server. Giữ dấu các lệnh đã gửi để đối chiếu khi kết nối lại.
      if (item.sent) this.uncertain.set(requestId, item.metadata)
      item.reject(new RequestError(error.code, error.message, item.sent, item.metadata))
    }
    // Bước 3: Chụp uncertain chưa đối chiếu rồi giải phóng các tập nội bộ.
    const requests = this.getUncertainRequests()
    this.pending.clear()
    this.uncertain.clear()
    this.acknowledged.clear()
    return requests
  }

  /**
   * @brief Đặt một timer cho deadline pending gần nhất.
   */
  private scheduleExpiry(): void {
    // Bước 1: Hủy timer cũ và dừng nếu broker đóng hoặc không còn pending.
    if (this.timer) clearTimeout(this.timer)
    this.timer = undefined
    if (!this.active || this.pending.size === 0) return
    // Bước 2: Tìm deadline sớm nhất.
    let next = Infinity
    for (const item of this.pending.values()) next = Math.min(next, item.deadline)
    // Bước 3: Đặt timer gọi quét timeout với thời gian chờ không âm.
    this.timer = setTimeout(() => this.expirePendingRequests(this.now()), Math.max(0, next - this.now()))
  }
}
