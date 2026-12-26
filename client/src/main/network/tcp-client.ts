/**
 * @file tcp-client.ts
 * @brief Duy trì TCP/TLS, HELLO, heartbeat, hàng đợi gửi và nhận dữ liệu.
 */
import { isIP } from 'node:net'
import { performance } from 'node:perf_hooks'
import { checkServerIdentity, connect } from 'node:tls'
import type { TLSSocket } from 'node:tls'
import type { ConnectionConfig } from '../config'
import type { Action, EventName, RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { HEARTBEAT_INTERVAL_MS, MAX_SEND_QUEUE_BYTES, REQUEST_TIMEOUT_MS } from '../../shared/protocol'
import { FrameDecoder, parseServerMessage, ProtocolError } from './protocol-codec'
import { ProtocolEvents } from './protocol-events'
import type { EventListener } from './protocol-events'
import { RequestBroker, RequestError } from './request-broker'
import type { RequestMetadata } from './request-broker'

export const MAX_UNCERTAIN_HISTORY = 256
type TransportState = 'disconnected' | 'connecting' | 'connected'
type StatusListener = (state: TransportState, error?: RequestError) => void

const certificateErrors = new Set([
  'UNABLE_TO_GET_ISSUER_CERT', 'UNABLE_TO_GET_CRL', 'UNABLE_TO_DECRYPT_CERT_SIGNATURE',
  'UNABLE_TO_DECRYPT_CRL_SIGNATURE', 'UNABLE_TO_DECODE_ISSUER_PUBLIC_KEY',
  'CERT_SIGNATURE_FAILURE', 'CRL_SIGNATURE_FAILURE', 'CERT_NOT_YET_VALID', 'CERT_HAS_EXPIRED',
  'CRL_NOT_YET_VALID', 'CRL_HAS_EXPIRED', 'ERROR_IN_CERT_NOT_BEFORE_FIELD', 'ERROR_IN_CERT_NOT_AFTER_FIELD',
  'ERROR_IN_CRL_LAST_UPDATE_FIELD', 'ERROR_IN_CRL_NEXT_UPDATE_FIELD', 'OUT_OF_MEM',
  'DEPTH_ZERO_SELF_SIGNED_CERT', 'SELF_SIGNED_CERT_IN_CHAIN', 'UNABLE_TO_GET_ISSUER_CERT_LOCALLY',
  'UNABLE_TO_VERIFY_LEAF_SIGNATURE', 'CERT_CHAIN_TOO_LONG', 'CERT_REVOKED', 'INVALID_CA',
  'PATH_LENGTH_EXCEEDED', 'INVALID_PURPOSE', 'CERT_UNTRUSTED', 'CERT_REJECTED', 'HOSTNAME_MISMATCH',
])

/**
 * @brief Phân loại lỗi hệ thống thành lỗi kết nối/TLS công khai.
 * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
 * @param secure Cho biết TLS đã được xác minh trước khi lỗi phát sinh hay chưa.
 * @return RequestError theo loại chứng chỉ, TLS, timeout hoặc kết nối.
 */
function transportError(error: unknown, secure = false): RequestError {
  // Bước 1: Lấy mã lỗi nếu đối tượng cung cấp.
  const code = error && typeof error === 'object' && 'code' in error ? error.code : undefined
  // Bước 2: Phân biệt EOF sau TLS với lỗi xác minh/TLS và timeout trước khi an toàn.
  if (secure && code === 'ERR_SSL_UNEXPECTED_EOF_WHILE_READING')
    return new RequestError('CONNECTION_CLOSED', 'Secure connection ended unexpectedly')
  if (typeof code === 'string' && (certificateErrors.has(code) || /^(ERR_TLS_|ERR_SSL_|ERR_OSSL_)/.test(code))) {
    return new RequestError('TLS_ERROR', 'Cannot establish or maintain a verified TLS connection')
  }
  if (code === 'ETIMEDOUT' && !secure) return new RequestError('CONNECT_TIMEOUT', 'Connection timed out')
  // Bước 3: Dùng CONNECTION_ERROR cho các lỗi truyền thông còn lại.
  return new RequestError('CONNECTION_ERROR', 'Cannot connect to or communicate with the server')
}

interface Transport {
  generation: number
  socket: TLSSocket
  decoder: FrameDecoder
  broker: RequestBroker
  secure: boolean
  ready: boolean
  blocked: boolean
  queue: { frame: Buffer; requestId: string }[]
  queuedBytes: number
  lastSent: number
  heartbeatEnabled: boolean
  heartbeatPending: boolean
  heartbeatTimer?: ReturnType<typeof setTimeout>
  connectTimer?: ReturnType<typeof setTimeout>
  frameTimer?: ReturnType<typeof setTimeout>
  resolve: (hello: ResponsePayloads['HELLO']) => void
  reject: (error: RequestError) => void
}

export class TcpClient {
  private generation = 0
  private transport: Transport | null = null
  private readonly events = new ProtocolEvents()
  private uncertain: Readonly<RequestMetadata>[] = []
  private readonly statusListeners = new Set<StatusListener>()
  private serverClock: { seconds: number; received: number } | null = null

  /**
   * @brief Ghi nhận thông tin client dùng cho HELLO trên mỗi kết nối.
   * @param hello Tên và phiên bản ứng dụng gửi lên server sau khi TLS sẵn sàng.
   */
  constructor(private readonly hello: RequestPayloads['HELLO']) {
    // Bước 1: Ghi nhận các tham số thành thuộc tính qua parameter properties; chưa thực hiện I/O.
  }

  /**
   * @brief Suy ra trạng thái từ transport và cờ HELLO hoàn tất.
   * @return disconnected, connecting hoặc connected.
   */
  get state(): TransportState {
    // Bước 1: Chỉ coi connected khi transport đã ready sau HELLO.
    return !this.transport ? 'disconnected' : this.transport.ready ? 'connected' : 'connecting'
  }

  /**
   * @brief Đọc thế hệ kết nối để loại kết quả cũ.
   * @return Số thế hệ hiện tại.
   */
  get connectionGeneration(): number {
    // Bước 1: Trả mốc thay đổi mỗi khi mở hoặc vô hiệu hóa transport.
    return this.generation
  }

  /**
   * @brief Ước lượng giờ server từ phản hồi và đồng hồ đơn điệu.
   * @return Giờ server theo giây hoặc null khi chưa connected/chưa có mốc.
   */
  get serverTime(): number | null {
    // Bước 1: Cộng thời gian performance.now đã trôi qua vào mốc server, không dùng giờ hệ thống client.
    return this.state === 'connected' && this.serverClock
      ? this.serverClock.seconds + Math.floor((performance.now() - this.serverClock.received) / 1000) : null
  }

  /**
   * @brief Đăng ký theo dõi trạng thái transport.
   * @param listener Hàm nhận thông báo đã được giới hạn dữ liệu công khai.
   * @return Hàm hủy listener.
   */
  subscribeStatus(listener: StatusListener): () => void {
    // Bước 1: Lưu listener trạng thái.
    this.statusListeners.add(listener)
    // Bước 2: Trả hàm gỡ listener khi bên gọi dọn dẹp.
    return () => { this.statusListeners.delete(listener) }
  }

  /**
   * @brief Thông báo trạng thái transport cho tất cả observer.
   * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
   */
  private notifyStatus(error?: RequestError): void {
    // Bước 1: Duyệt bản chụp listener, truyền trạng thái/lỗi và cô lập lỗi của observer.
    for (const listener of [...this.statusListeners]) {
      try { listener(this.state, error) } catch { /* An observer cannot interrupt transport cleanup. */ }
    }
  }

  /**
   * @brief Mở TCP/TLS có xác minh chứng chỉ rồi trao đổi HELLO.
   * @param config Cấu hình host, port, tên xác minh TLS và CA tin cậy.
   * @return Promise phản hồi HELLO; bị từ chối khi TLS, giao thức hoặc kết nối lỗi.
   */
  connectTransport(config: ConnectionConfig): Promise<ResponsePayloads['HELLO']> {
    // Bước 1: Không cho mở chồng transport; tăng generation và bỏ mốc giờ server cũ.
    if (this.transport) return Promise.reject(new RequestError('INVALID_STATE', 'Disconnect before connecting again'))
    const generation = ++this.generation
    this.serverClock = null
    return new Promise((resolve, reject) => {
      let socket: TLSSocket
      try {
        // Bước 2: Mở TLS trên TCP với CA, tên server và kiểm tra chứng chỉ được cấu hình.
        socket = connect({ host: config.host, port: config.port, ca: config.ca, minVersion: 'TLSv1.2',
          rejectUnauthorized: true, servername: isIP(config.serverName) ? undefined : config.serverName,
          checkServerIdentity: (_hostname, certificate) => checkServerIdentity(config.serverName, certificate) })
      } catch (error) {
        // Lỗi tạo socket xảy ra trước khi gắn listener nên phải từ chối Promise kết nối ngay tại đây.
        reject(transportError(error))
        return
      }
      // Bước 3: Tạo decoder, broker, hàng đợi và timer riêng cho thế hệ kết nối mới.
      const connection: Transport = {
        generation, socket, decoder: new FrameDecoder(),
        broker: new RequestBroker(generation, (frame, requestId) => this.queueFrame(connection, frame, requestId)),
        secure: false, ready: false, blocked: false, queue: [], queuedBytes: 0, lastSent: performance.now(),
        heartbeatEnabled: false, heartbeatPending: false, resolve, reject,
      }
      this.transport = connection
      connection.connectTimer = setTimeout(() => {
        if (this.isCurrent(connection)) this.handleTransportFailure(new RequestError('CONNECT_TIMEOUT', 'TLS connection timed out'))
      }, REQUEST_TIMEOUT_MS)
      // Bước 4: Khi TLS được xác minh, hủy timeout kết nối và gửi HELLO; chưa công bố ready trước phản hồi.
      socket.once('secureConnect', () => {
        if (!this.isCurrent(connection)) return
        // Không gửi HELLO khi chứng chỉ của đầu bên kia chưa được xác thực.
        if (!socket.authorized) {
          this.handleTransportFailure(new RequestError('TLS_ERROR', 'Server certificate verification failed'))
          return
        }
        clearTimeout(connection.connectTimer)
        connection.connectTimer = undefined
        connection.secure = true
        socket.setNoDelay(true)
        this.performHello(connection)
      })
      // Bước 5: Đăng ký đọc dữ liệu, tiếp tục gửi khi drain và dọn transport khi error/end/close.
      socket.on('data', bytes => this.receive(connection, bytes))
      socket.on('drain', () => {
        if (!this.isCurrent(connection)) return
        connection.blocked = false
        this.flush(connection)
      })
      socket.on('error', error => {
        // Sự kiện lỗi có thể đến sau khi đã kết nối lại. Chỉ dọn đúng socket phát sinh lỗi.
        if (this.isCurrent(connection)) this.handleTransportFailure(transportError(error, connection.secure))
      })
      socket.once('end', () => {
        if (!this.isCurrent(connection)) return
        try { connection.decoder.finish() } catch {
          // EOF khi còn thiếu byte là frame bị cắt. Không chuyển phần dữ liệu dở lên tầng ứng dụng.
          this.handleTransportFailure(new RequestError('CONNECTION_CLOSED', 'Connection ended during a frame'))
          return
        }
        this.handleTransportFailure(new RequestError('CONNECTION_CLOSED', 'Server closed the connection'))
      })
      socket.once('close', () => {
        if (this.isCurrent(connection)) this.handleTransportFailure(new RequestError('CONNECTION_CLOSED', 'Connection closed'))
      })
      // Bước 6: Thông báo connecting cho các tầng theo dõi.
      this.notifyStatus()
    })
  }

  /**
   * @brief Chuyển yêu cầu nghiệp vụ tới broker của socket đã hoàn tất HELLO.
   *
   * @par Liên kết nghiệp vụ
   * Controller → TcpClient.sendRequest() → RequestBroker.sendRequest() → encodeFrame() → queueFrame() → flush().
   * Server phân phối theo action tại server/src/router.c. Khi nhận phản hồi, receive() chuyển cho
   * RequestBroker.handleResponse() ghép theo request_id.
   *
   * @param action Tên thao tác được phép gửi theo giao thức.
   * @param payload Payload tương ứng với action hoặc event.
   * @return Promise payload phản hồi hoặc lỗi trạng thái.
   */
  sendRequest<A extends Action>(action: A, payload: RequestPayloads[A]): Promise<ResponsePayloads[A]> {
    // Bước 1: Lấy transport và từ chối nếu chưa ready hoặc bên gọi tự gửi HELLO.
    const connection = this.transport
    // Từ chối lệnh nghiệp vụ trước khi bắt tay xong và chặn gửi HELLO lần hai qua API này.
    if (!connection?.ready || action === 'HELLO') {
      return Promise.reject(new RequestError('INVALID_STATE', 'A completed HELLO is required'))
    }
    // Bước 2: Giao broker tạo ID, đóng frame và chờ response.
    return connection.broker.sendRequest(action, payload)
  }

  /**
   * @brief Đăng ký listener theo tên event qua bộ phân phối.
   * @param name Tên sự kiện giao thức được phép đăng ký.
   * @param listener Hàm nhận thông báo đã được giới hạn dữ liệu công khai.
   * @return Hàm hủy listener.
   */
  subscribeEvent<E extends EventName>(name: E, listener: EventListener<E>): () => void {
    // Bước 1: Chuyển tên event và listener cho ProtocolEvents.
    return this.events.subscribeEvent(name, listener)
  }

  /**
   * @brief Gộp yêu cầu chưa rõ kết quả của transport cũ và hiện tại.
   * @return Danh sách bản sao metadata cần đối chiếu.
   */
  getUncertainRequests(): Readonly<RequestMetadata>[] {
    // Bước 1: Sao chép lịch sử cũ và nối các mục uncertain của broker hiện tại.
    return [...this.uncertain.map(item => ({ ...item })), ...(this.transport?.broker.getUncertainRequests() ?? [])]
  }

  /**
   * @brief Bỏ các mục uncertain đã được tính năng đối chiếu.
   * @param requests Metadata các yêu cầu chưa rõ kết quả đã được đối chiếu.
   */
  acknowledgeUncertainRequests(requests: readonly Readonly<RequestMetadata>[]): void {
    // Bước 1: Lọc lịch sử theo đủ requestId, generation và action.
    this.uncertain = this.uncertain.filter(item => !requests.some(request => request.requestId === item.requestId
      && request.generation === item.generation && request.action === item.action))
    // Bước 2: Báo broker hiện tại acknowledge cùng danh sách nếu còn kết nối.
    this.transport?.broker.acknowledgeUncertainRequests(requests)
  }

  /**
   * @brief Bật PING định kỳ sau khi HELLO hoàn tất.
   */
  startHeartbeat(): void {
    // Bước 1: Chỉ tiếp tục với transport ready.
    const connection = this.transport
    if (!connection?.ready) return
    // Bước 2: Bật cờ và lập lịch heartbeat theo lần gửi gần nhất.
    connection.heartbeatEnabled = true
    this.armHeartbeat(connection)
  }

  /**
   * @brief Ngừng timer heartbeat của transport hiện tại.
   */
  stopHeartbeat(): void {
    // Bước 1: Bỏ qua nếu không còn transport.
    const connection = this.transport
    if (!connection) return
    // Bước 2: Tắt cờ, hủy timer và bỏ tham chiếu timer.
    connection.heartbeatEnabled = false
    clearTimeout(connection.heartbeatTimer)
    connection.heartbeatTimer = undefined
  }

  /**
   * @brief Đóng transport theo thao tác người dùng hoặc tắt ứng dụng.
   * @param reason Lý do ngắt do người dùng hoặc tắt ứng dụng.
   */
  disconnectTransport(reason: 'user' | 'shutdown' = 'user'): void {
    // Bước 1: Tạo lý do đóng phù hợp rồi dùng chung luồng dọn kết nối.
    this.handleTransportFailure(new RequestError('CONNECTION_CLOSED', reason === 'shutdown' ? 'Application is shutting down' : 'Client disconnected'))
  }

  /**
   * @brief Vô hiệu hóa transport lỗi, giữ metadata uncertain và giải phóng socket.
   * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
   */
  handleTransportFailure(error: unknown): void {
    // Bước 1: Bỏ qua khi đã dọn; chuẩn hóa lỗi transport/giao thức.
    const connection = this.transport
    if (!connection) return
    const failure = error instanceof RequestError ? error : new RequestError(
      error instanceof ProtocolError ? 'PROTOCOL_ERROR' : 'CONNECTION_ERROR', 'Secure connection failed')
    // Bước 2: Dừng heartbeat, bỏ transport hiện tại và tăng generation để callback cũ bị loại.
    this.stopHeartbeat()
    this.transport = null
    ++this.generation
    // Bước 3: Hủy timer, đóng broker và giữ lịch sử uncertain có giới hạn.
    clearTimeout(connection.connectTimer)
    clearTimeout(connection.frameTimer)
    this.uncertain = this.uncertain.concat(connection.broker.close(failure)).slice(-MAX_UNCERTAIN_HISTORY)
    // Bước 4: Xóa bộ đệm/hàng đợi, reject lượt mở, hủy socket và công bố disconnected.
    connection.decoder.reset()
    connection.queue = []
    connection.queuedBytes = 0
    connection.reject(failure)
    connection.socket.destroy()
    this.notifyStatus(failure)
  }

  /**
   * @brief Dọn toàn bộ transport, listener và lịch sử đối chiếu khi thoát.
   */
  dispose(): void {
    // Bước 1: Đóng socket theo lý do shutdown.
    this.disconnectTransport('shutdown');
    // Bước 2: Giải phóng listener trạng thái, event và metadata uncertain.
    this.statusListeners.clear(); this.events.clear(); this.uncertain = []
  }

  /**
   * @brief Kiểm tra callback còn thuộc transport hiện hành.
   * @param connection Transport chứa socket, decoder, broker và generation của lượt kết nối.
   * @return true nếu cùng đối tượng transport và generation.
   */
  private isCurrent(connection: Transport): boolean {
    // Bước 1: Đối chiếu cả tham chiếu kết nối và số thế hệ trước khi xử lý callback.
    return this.transport === connection && this.generation === connection.generation
  }

  /**
   * @brief Gửi HELLO nội bộ và hoàn tất Promise mở kết nối.
   *
   * @par Luồng Client → Server — performHello() → HELLO → handle_hello() → protocol_build_success()
   *
   * Handler trong system_handler.c trả cấu hình giao thức trực tiếp, không truy vấn SQLite.
   *
   * @param connection Transport chứa socket, decoder, broker và generation của lượt kết nối.
   */
  private performHello(connection: Transport): void {
    // Bước 1: Gửi HELLO qua broker; bỏ phản hồi cũ, bật heartbeat và resolve hoặc dọn transport khi lỗi.
    void connection.broker.sendRequest('HELLO', this.hello).then(hello => {
      if (!this.isCurrent(connection)) return
      this.startHeartbeat()
      connection.resolve(hello)
    }, error => {
      // Nếu HELLO thất bại, đóng đúng kết nối đang bắt tay để không giữ socket chưa sẵn sàng.
      if (this.isCurrent(connection)) this.handleTransportFailure(error)
    })
  }

  /**
   * @brief Nhận byte đã giải mã TLS, tách frame và xử lý response/event.
   * @param connection Transport chứa socket, decoder, broker và generation của lượt kết nối.
   * @param bytes Dữ liệu byte nhận được cần phân tích hoặc ghép.
   */
  private receive(connection: Transport, bytes: Buffer): void {
    // Bước 1: Bỏ dữ liệu socket cũ, yêu cầu TLS đã được xác minh.
    if (!this.isCurrent(connection)) return
    try {
      // Không chuyển dữ liệu lên decoder khi TLS chưa được xác minh.
      if (!connection.secure) throw new ProtocolError('Application data received before verified TLS')
      let completed = 0
      // Bước 2: Ghép frame rồi kiểm tra JSON; response đi vào broker và cập nhật giờ server, event đi nhánh riêng.
      connection.decoder.feed(bytes, frame => {
        if (!this.isCurrent(connection)) return false
        ++completed
        const message = parseServerMessage(frame)
        if (!message) return true
        if (message.type === 'response') {
          const outcome = connection.broker.handleResponse(message)
          this.serverClock = { seconds: Math.max(this.serverTime ?? 0, message.server_time), received: performance.now() }
          if (message.action === 'HELLO' && message.ok && outcome === 'settled') {
            connection.ready = true
            this.notifyStatus()
          }
        } else {
          // Chỉ phân phối sự kiện nghiệp vụ sau khi hoàn tất HELLO.
          if (!connection.ready) throw new ProtocolError('Event received before HELLO')
          this.events.handleEvent(message)
        }
        return this.isCurrent(connection)
      })
      if (!this.isCurrent(connection)) return
      // Bước 3: Hủy timeout frame đã hoàn tất và đặt timer nếu còn frame nhận dở.
      if (completed > 0 || !connection.decoder.hasPending) {
        clearTimeout(connection.frameTimer)
        connection.frameTimer = undefined
      }
      // Giới hạn thời gian giữ frame dở để một bên gửi thiếu dữ liệu không chiếm bộ đệm vô hạn.
      if (connection.decoder.hasPending && !connection.frameTimer) {
        connection.frameTimer = setTimeout(() => {
          if (this.isCurrent(connection)) this.handleTransportFailure(new RequestError('FRAME_TIMEOUT', 'Incomplete frame timed out'))
        }, REQUEST_TIMEOUT_MS)
      }
    } catch (error) {
      // Bước 4: Chỉ đóng transport hiện tại nếu gặp lỗi frame hoặc thông điệp.
      if (this.isCurrent(connection)) this.handleTransportFailure(error)
    }
  }

  /**
   * @brief Xếp frame chờ gửi và áp dụng giới hạn bộ nhớ hàng đợi.
   * @param connection Transport chứa socket, decoder, broker và generation của lượt kết nối.
   * @param frame Buffer frame đã được codec đóng gói.
   * @param requestId Mã yêu cầu duy nhất trong broker.
   */
  private queueFrame(connection: Transport, frame: Buffer, requestId: string): void {
    // Bước 1: Kiểm tra TLS/current, loại các request không còn pending và tính lại số byte chờ.
    if (!this.isCurrent(connection) || !connection.secure) throw new RequestError('CONNECTION_CLOSED', 'TLS connection is not ready')
    connection.queue = connection.queue.filter(item => connection.broker.isPending(item.requestId))
    connection.queuedBytes = connection.queue.reduce((total, item) => total + item.frame.length, 0)
    // Bước 2: Tính cả writableLength của socket; đóng kết nối nếu vượt giới hạn.
    // Tính cả byte đang chờ trong socket. Nếu vượt trần, đóng kết nối thay vì bỏ âm thầm một frame.
    if (connection.queuedBytes + connection.socket.writableLength + frame.length > MAX_SEND_QUEUE_BYTES) {
      this.handleTransportFailure(new RequestError('QUEUE_OVERFLOW', 'Connection send queue is full'))
      throw new RequestError('QUEUE_OVERFLOW', 'Connection send queue is full')
    }
    // Bước 3: Xếp frame với requestId, tăng số byte và thử flush ngay.
    connection.queue.push({ frame, requestId })
    connection.queuedBytes += frame.length
    this.flush(connection)
  }

  /**
   * @brief Gửi tuần tự các frame còn pending cho tới khi socket cần drain.
   * @param connection Transport chứa socket, decoder, broker và generation của lượt kết nối.
   */
  private flush(connection: Transport): void {
    // Bước 1: Chỉ gửi khi đúng transport, chưa backpressure và còn frame.
    while (this.isCurrent(connection) && !connection.blocked && connection.queue.length > 0) {
      // Bước 2: Lấy frame đầu hàng đợi, giảm byte chờ và bỏ request đã hết hạn.
      const item = connection.queue.shift()!
      connection.queuedBytes -= item.frame.length
      // Yêu cầu có thể đã hết hạn khi chờ socket rảnh. Không ghi frame đã bị broker loại bỏ.
      if (!connection.broker.markSent(item.requestId)) continue
      try {
        // Bước 3: Giao frame cho TLSSocket.write, ghi mốc gửi và dừng nếu write trả false.
        const writable = connection.socket.write(item.frame, error => {
          // Lỗi ghi bất đồng bộ chỉ được phép đóng socket đã nhận frame này.
          if (error && this.isCurrent(connection)) this.handleTransportFailure(new RequestError('CONNECTION_ERROR', 'Cannot write to TLS socket'))
        })
        connection.lastSent = performance.now()
        // false báo bộ đệm đầy. Đợi drain rồi ghi tiếp, không gửi lại frame vừa được chấp nhận.
        if (!writable) connection.blocked = true
        // Bước 4: Cập nhật heartbeat khi phù hợp; dọn transport nếu ghi lỗi.
        if (connection.ready && connection.heartbeatEnabled && !connection.heartbeatPending) this.armHeartbeat(connection)
      } catch (error) {
        // Nếu write ném lỗi ngay, dọn kết nối như khi callback báo lỗi để giải quyết các Promise còn chờ.
        this.handleTransportFailure(error)
      }
    }
  }

  /**
   * @brief Lập lịch PING theo thời gian nhàn rỗi sau lần gửi gần nhất.
   *
   * @par Luồng Client → Server — armHeartbeat() → PING → handle_ping() → protocol_build_success()
   *
   * Handler trong system_handler.c trả phản hồi trực tiếp, không truy vấn SQLite.
   *
   * @param connection Transport chứa socket, decoder, broker và generation của lượt kết nối.
   */
  private armHeartbeat(connection: Transport): void {
    // Bước 1: Hủy lịch cũ, dừng nếu đã tắt heartbeat, đang chờ PING hoặc socket không còn hiện tại.
    clearTimeout(connection.heartbeatTimer)
    // Bước 2: Đợi phần thời gian còn lại; gửi một PING rồi lập lịch tiếp khi thành công, dọn transport khi lỗi.
    connection.heartbeatTimer = undefined
    if (!connection.heartbeatEnabled || connection.heartbeatPending || !this.isCurrent(connection)) return
    connection.heartbeatTimer = setTimeout(() => {
      if (!this.isCurrent(connection) || !connection.heartbeatEnabled) return
      connection.heartbeatPending = true
      void this.sendRequest('PING', {}).then(() => {
        if (!this.isCurrent(connection)) return
        connection.heartbeatPending = false
        this.armHeartbeat(connection)
      }, error => {
        // PING thất bại chỉ làm mất hiệu lực kết nối đã gửi nó, không ảnh hưởng phiên vừa kết nối lại.
        if (this.isCurrent(connection)) this.handleTransportFailure(error)
      })
    }, Math.max(0, HEARTBEAT_INTERVAL_MS - (performance.now() - connection.lastSent)))
  }
}
