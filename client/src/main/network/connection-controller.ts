/**
 * @file connection-controller.ts
 * @brief Quản lý trạng thái kết nối công khai và định danh server đang được sử dụng.
 */
import type { ConnectionConfig } from '../config'
import type { ConnectionStatus, IpcResult, Unsubscribe } from '../../shared/ipc'
import type { AppError } from '../../shared/errors'
import type { TcpClient } from './tcp-client'
import { RequestError } from './request-broker'
import { serverIdentity } from '../auth/session-store'

const messages: Record<string, string> = {
  CONFIGURATION_ERROR: 'Chưa thể kết nối máy chủ. Vui lòng kiểm tra cài đặt kết nối.',
  TLS_ERROR: 'Không thể xác minh máy chủ. Vui lòng kiểm tra cài đặt kết nối.',
  CONNECT_TIMEOUT: 'Kết nối quá thời gian chờ. Vui lòng kiểm tra mạng và thử lại.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng kết nối lại.',
  CONNECTION_ERROR: 'Không thể kết nối máy chủ. Vui lòng kiểm tra mạng và thử lại.',
  CONNECTION_CLOSED: 'Đã ngắt kết nối máy chủ.',
  FRAME_TIMEOUT: 'Kết nối bị gián đoạn khi nhận dữ liệu. Vui lòng kết nối lại.',
  PROTOCOL_ERROR: 'Không thể đọc phản hồi từ máy chủ. Vui lòng kết nối lại.',
  UNSUPPORTED_VERSION: 'Ứng dụng và máy chủ không tương thích. Vui lòng liên hệ người quản lý máy chủ.',
  QUEUE_OVERFLOW: 'Chưa thể gửi yêu cầu. Vui lòng chờ một chút rồi thử lại.',
  REQUEST_LIMIT: 'Có quá nhiều yêu cầu cùng lúc. Vui lòng chờ một chút rồi thử lại.',
}

/**
 * @brief Chuẩn hóa lỗi kết nối để trả cho Renderer.
 * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
 * @return Lỗi công khai với thông báo tiếng Việt.
 */
function publicError(error: unknown): AppError {
  // Bước 1: Chọn mã kết nối đã biết hoặc CONNECTION_ERROR.
  const code = error instanceof RequestError && Object.hasOwn(messages, error.code) ? error.code : 'CONNECTION_ERROR'
  // Bước 2: Trả thông báo an toàn, không gửi lỗi nội bộ sang giao diện.
  return { code, message: messages[code], details: {} }
}

export class ConnectionController {
  private status: ConnectionStatus = { state: 'disconnected', message: null }
  private readonly listeners = new Set<(status: ConnectionStatus) => void>()
  private pending?: Promise<IpcResult<ConnectionStatus>>
  private operation = 0
  private stopping = false
  private disposed = false
  private readonly unsubscribe: Unsubscribe
  private activeConfig: ConnectionConfig | null = null

  /**
   * @brief Theo dõi transport và nhận bộ nạp cấu hình kết nối.
   * @param network TCP client dùng chung do Main khởi tạo.
   * @param loadConfig Hàm đọc cấu hình kết nối hiện tại từ nguồn tin cậy trong Main.
   */
  constructor(private readonly network: Pick<TcpClient, 'connectTransport' | 'disconnectTransport' | 'subscribeStatus'>,
    private readonly loadConfig: () => ConnectionConfig | null) {
    // Bước 1: Đăng ký cập nhật trạng thái; bỏ thông báo khi đang ngắt chủ động hoặc đã dọn controller.
    this.unsubscribe = network.subscribeStatus((state, error) => {
      if (!this.stopping && !this.disposed) this.publish({ state, message: error ? publicError(error).message : null })
    })
  }

  /**
   * @brief Đọc bản sao trạng thái kết nối công khai.
   * @return Trạng thái và thông báo hiện tại.
   */
  getConnectionStatus(): ConnectionStatus {
    // Bước 1: Sao chép trạng thái để bên gọi không sửa dữ liệu nội bộ.
    return { ...this.status }
  }

  /**
   * @brief Lấy định danh server chỉ khi kết nối đã sẵn sàng.
   * @return Identity đang kết nối hoặc null.
   */
  getServerIdentity(): string | null {
    // Bước 1: Chỉ cung cấp identity của cấu hình đã thử khi trạng thái là connected.
    return this.status.state === 'connected' ? this.getAttemptedServerIdentity() : null
  }

  /**
   * @brief Lấy định danh cấu hình của lần kết nối gần nhất.
   * @return Identity của activeConfig hoặc null nếu chưa có lượt mở.
   */
  getAttemptedServerIdentity(): string | null {
    // Bước 1: Băm cấu hình đã chụp khi mở kết nối, không đọc cấu hình vừa sửa trên UI.
    return this.activeConfig ? serverIdentity(this.activeConfig) : null
  }

  /**
   * @brief Đọc identity từ cấu hình kết nối hiện được lưu.
   * @return Identity cấu hình hoặc null; có thể ném lỗi nạp cấu hình.
   */
  getConfiguredServerIdentity(): string | null {
    // Bước 1: Đọc cấu hình mới nhất từ settings/env.
    const config = this.loadConfig()
    // Bước 2: Tính identity nếu đã có cấu hình.
    return config ? serverIdentity(config) : null
  }

  /**
   * @brief Thông báo trạng thái đang chờ thử kết nối lại.
   */
  setReconnecting(): void {
    // Bước 1: Chỉ chuyển disconnected sang reconnecting khi controller còn hoạt động.
    if (!this.disposed && this.status.state === 'disconnected') this.publish({ state: 'reconnecting', message: this.status.message })
  }

  /**
   * @brief Đăng ký theo dõi trạng thái kết nối.
   * @param listener Hàm nhận thông báo đã được giới hạn dữ liệu công khai.
   * @return Hàm gỡ listener.
   */
  onConnectionStatus(listener: (status: ConnectionStatus) => void): Unsubscribe {
    // Bước 1: Lưu listener.
    this.listeners.add(listener)
    // Bước 2: Trả hàm hủy đăng ký để tránh giữ listener thừa.
    return () => { this.listeners.delete(listener) }
  }

  /**
   * @brief Mở một lượt TCP/TLS và HELLO, gộp các lời gọi kết nối đồng thời.
   * @return Promise kết quả IPC kết nối hoặc lỗi đã chuẩn hóa.
   */
  connect(): Promise<IpcResult<ConnectionStatus>> {
    // Bước 1: Từ chối sau dispose; tái sử dụng Promise đang mở hoặc trạng thái đã connected.
    if (this.disposed) return Promise.resolve({ ok: false, error: publicError(new RequestError('CONNECTION_CLOSED', '')) })
    if (this.pending) return this.pending
    if (this.status.state === 'connected') return Promise.resolve({ ok: true, data: this.getConnectionStatus() })
    // Bước 2: Tạo số lượt mới và bỏ cấu hình đã thử trước đó.
    this.activeConfig = null
    const operation = ++this.operation
    const pending = Promise.resolve().then(async (): Promise<IpcResult<ConnectionStatus>> => {
      try {
        // Một yêu cầu kết nối mới hoặc thao tác hủy đã thay thế lần này, không mở thêm socket.
        if (operation !== this.operation) throw new RequestError('CONNECTION_CLOSED', '')
        // Bước 3: Nạp/chụp cấu hình rồi chờ transport hoàn tất TLS và HELLO.
        const config = this.loadConfig()
        if (!config) throw new RequestError('CONFIGURATION_ERROR', '')
        this.activeConfig = { ...config, ca: config.ca && Buffer.from(config.ca) }
        await this.network.connectTransport(config)
        // Bước 4: Chỉ trả thành công nếu lượt mở còn hiện hành; chuẩn hóa lỗi và gỡ Promise của đúng lượt.
        // Chỉ công bố thành công nếu vẫn là lần kết nối hiện tại và transport còn hoạt động.
        if (operation !== this.operation || this.status.state !== 'connected') throw new RequestError('CONNECTION_CLOSED', '')
        return { ok: true, data: this.getConnectionStatus() }
      } catch (error) {
        // Chỉ lần kết nối hiện hành được đổi trạng thái giao diện. Lần cũ vẫn nhận lỗi đã lọc.
        const safe = publicError(error)
        if (operation === this.operation && !this.disposed) this.publish({ state: 'disconnected', message: safe.message })
        return { ok: false, error: safe }
      } finally {
        if (operation === this.operation) this.pending = undefined
      }
    })
    // Bước 5: Lưu Promise dùng chung và công bố connecting trước khi trả cho bên gọi.
    this.pending = pending
    this.publish({ state: 'connecting', message: null })
    return pending
  }

  /**
   * @brief Hủy lượt kết nối đang mở và đóng transport chủ động.
   * @return Kết quả IPC trạng thái disconnected.
   */
  disconnect(): IpcResult<ConnectionStatus> {
    // Bước 1: Tăng số lượt để phản hồi mở kết nối cũ không còn hiệu lực, bỏ pending.
    ++this.operation
    this.pending = undefined
    // Bước 2: Đóng transport trong cờ ngắt chủ động để tránh công bố lặp.
    this.stopping = true
    try { this.network.disconnectTransport() } finally { this.stopping = false }
    // Bước 3: Công bố ngắt kết nối và trả kết quả.
    this.publish({ state: 'disconnected', message: null })
    return { ok: true, data: this.getConnectionStatus() }
  }

  /**
   * @brief Gỡ theo dõi transport và dọn controller kết nối.
   */
  dispose(): void {
    // Bước 1: Ngăn thông báo mới và gỡ listener transport.
    this.disposed = true
    this.unsubscribe()
    // Bước 2: Đóng kết nối, vô hiệu hóa lượt mở rồi xóa listener giao diện.
    this.disconnect()
    this.listeners.clear()
  }

  /**
   * @brief Phát trạng thái kết nối khi nội dung thực sự thay đổi.
   * @param status Trạng thái mới cần công bố cho các listener.
   */
  private publish(status: ConnectionStatus): void {
    // Bước 1: Bỏ trạng thái trùng để không phát sự kiện thừa.
    if (status.state === this.status.state && status.message === this.status.message) return
    // Bước 2: Lưu bản sao rồi thông báo từng listener, cô lập lỗi listener.
    this.status = { ...status }
    for (const listener of [...this.listeners]) {
      try { listener(this.getConnectionStatus()) } catch { /* Keep other windows and cleanup independent. */ }
    }
  }
}
