/**
 * @file auth-controller.ts
 * @brief Điều phối tài khoản, phiên đăng nhập và khôi phục kết nối.
 */
import type { AppError } from '../../shared/errors'
import { performance } from 'node:perf_hooks'
import type { AuthState, ConnectionStatus, IpcResult, Unsubscribe } from '../../shared/ipc'
import type { SessionCredentials, User } from '../../shared/models'
import type { RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import type { ConnectionController } from '../network/connection-controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request-broker'
import { ReconnectScheduler } from '../network/reconnect-scheduler'
import { requestChecks } from '../network/wire-validation'
import type { SessionStore } from './session-store'

const messages: Record<string, string> = {
  INVALID_PAYLOAD: 'Vui lòng kiểm tra lại thông tin đã nhập.',
  INVALID_CREDENTIALS: 'Tên đăng nhập hoặc mật khẩu không đúng.',
  USERNAME_TAKEN: 'Tên đăng nhập đã được sử dụng. Vui lòng chọn tên khác.',
  ALREADY_AUTHENTICATED: 'Bạn đã đăng nhập. Hãy đăng xuất trước khi đổi tài khoản.',
  AUTH_REQUIRED: 'Vui lòng đăng nhập để tiếp tục.',
  INVALID_SESSION: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  INVALID_STATE: 'Chưa thể thực hiện yêu cầu này. Vui lòng thử lại.',
  SERVER_BUSY: 'Máy chủ đang bận. Vui lòng thử lại sau.',
  INTERNAL_ERROR: 'Không thể hoàn tất yêu cầu. Vui lòng thử lại.',
  CONNECTION_CLOSED: 'Đã ngắt kết nối máy chủ.',
  CONNECTION_ERROR: 'Không thể kết nối máy chủ. Vui lòng kiểm tra mạng và thử lại.',
  CONNECT_TIMEOUT: 'Kết nối quá thời gian chờ. Vui lòng thử lại.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng thử lại sau.',
  TLS_ERROR: 'Không thể xác minh máy chủ. Vui lòng kiểm tra cài đặt kết nối.',
  PROTOCOL_ERROR: 'Không thể đọc phản hồi từ máy chủ. Vui lòng kết nối lại.',
  UNSUPPORTED_VERSION: 'Ứng dụng và máy chủ không tương thích. Vui lòng liên hệ người quản lý máy chủ.',
  REQUEST_LIMIT: 'Có quá nhiều yêu cầu cùng lúc. Vui lòng chờ một chút rồi thử lại.',
  QUEUE_OVERFLOW: 'Chưa thể gửi yêu cầu. Vui lòng chờ một chút rồi thử lại.',
  SESSION_STORAGE_ERROR: 'Không thể cập nhật thông tin đăng nhập đã lưu trên máy. Vui lòng thử lại.',
  OUTCOME_UNKNOWN: 'Chưa xác nhận được kết quả do mất kết nối. Vui lòng kết nối lại và kiểm tra trước khi thử lại.',
}

const retryable = new Set(['CONNECTION_CLOSED', 'CONNECTION_ERROR', 'CONNECT_TIMEOUT', 'REQUEST_TIMEOUT', 'FRAME_TIMEOUT', 'SERVER_BUSY'])
type AccountAction = 'REGISTER' | 'LOGIN' | 'GET_PROFILE' | 'UPDATE_PROFILE'
type Operation = { epoch: number; generation: number; identity: string }
type Recovery = () => void | Promise<void>

/**
 * @brief Sao chép các trường hồ sơ được phép công bố.
 * @param user Hồ sơ người dùng cần sao chép hoặc công bố.
 * @return Bản sao người dùng, không chứa token phiên.
 */
function userCopy(user: User): User {
  // Bước 1: Chỉ lấy id, tên đăng nhập, tên hiển thị và vai trò.
  return { id: user.id, username: user.username, display_name: user.display_name, role: user.role }
}

/**
 * @brief Đổi lỗi tài khoản thành thông báo an toàn cho giao diện.
 * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
 * @return Mã lỗi và thông báo công khai, không chuyển chi tiết nhạy cảm.
 */
function publicError(error: unknown): AppError {
  // Bước 1: Ưu tiên OUTCOME_UNKNOWN, sau đó dùng mã đã biết hoặc INTERNAL_ERROR.
  const code = error instanceof RequestError && error.outcomeUnknown ? 'OUTCOME_UNKNOWN'
    : error instanceof RequestError && Object.hasOwn(messages, error.code) ? error.code : 'INTERNAL_ERROR'
  // Bước 2: Trả thông báo tiếng Việt với details rỗng.
  return { code, message: messages[code], details: {} }
}

export class AuthController {
  private state: AuthState = { status: 'unauthenticated', user: null }
  private readonly listeners = new Set<(state: AuthState) => void>()
  private readonly recovery = new Set<Recovery>()
  private readonly unsubscribe: Unsubscribe[]
  private readonly reconnect = new ReconnectScheduler()
  private identity: string | null = null
  private credentials: SessionCredentials | null = null
  private confirmedSession: Pick<Operation, 'generation' | 'identity'> | null = null
  private enabled = true
  private disposed = false
  private epoch = 0
  private opening = 0
  private busy: Operation | null = null
  private loggingOut = false
  private expiryTimer?: ReturnType<typeof setTimeout>
  private expiryDeadline: number | null = null

  /**
   * @brief Gắn quản lý phiên với server cấu hình và các sự kiện transport.
   * @param network TCP client dùng chung do Main khởi tạo.
   * @param connection Controller kết nối dùng chung.
   * @param store Kho credentials phân vùng theo server.
   */
  constructor(private readonly network: TcpClient, private readonly connection: ConnectionController,
    private readonly store: SessionStore) {
    // Bước 1: Lấy định danh server cấu hình, xử lý trường hợp cấu hình chưa đọc được.
    try {
      this.identity = connection.getConfiguredServerIdentity()
    } catch { this.credentials = null } // Không xác định được máy chủ thì bỏ thông tin phiên trong bộ nhớ để tránh dùng nhầm token.
    // Bước 2: Theo dõi kết nối và SESSION_ENDED để khôi phục hoặc kết thúc phiên.
    this.unsubscribe = [
      network.subscribeStatus((state, error) => {
        if (this.disposed) return
        if (state === 'connected') void this.connected()
        if (state === 'disconnected') this.disconnected(error)
      }),
      network.subscribeEvent('SESSION_ENDED', payload => {
        this.endSession(payload.reason !== 'replaced')
      }),
    ]
  }

  /**
   * @brief Đọc trạng thái đăng nhập mà không lộ thông tin khôi phục phiên.
   * @return Bản sao trạng thái và hồ sơ công khai.
   */
  getAuthState(): AuthState {
    // Bước 1: Sao chép trạng thái và người dùng; không trả credentials.
    return { status: this.state.status, user: this.state.user ? userCopy(this.state.user) : null }
  }

  /**
   * @brief Đăng ký theo dõi thay đổi trạng thái đăng nhập.
   * @param listener Hàm nhận thông báo đã được giới hạn dữ liệu công khai.
   * @return Hàm hủy đăng ký listener.
   */
  onAuthState(listener: (state: AuthState) => void): Unsubscribe {
    // Bước 1: Lưu listener trong tập theo dõi.
    this.listeners.add(listener)
    // Bước 2: Cung cấp hàm xóa đúng listener khi bên gọi dọn dẹp.
    return () => { this.listeners.delete(listener) }
  }

  /**
   * @brief Đăng ký tác vụ đọc lại dữ liệu sau khi khôi phục phiên.
   * @param hook Tác vụ đọc lại trạng thái sau khi phiên được khôi phục.
   * @return Hàm gỡ tác vụ khôi phục.
   */
  registerRecoveryHook(hook: Recovery): Unsubscribe {
    // Bước 1: Lưu hook của tính năng cần đồng bộ lại.
    this.recovery.add(hook)
    // Bước 2: Trả hàm gỡ hook khi tính năng ngừng hoạt động.
    return () => { this.recovery.delete(hook) }
  }

  /**
   * @brief Tiếp nhận lỗi API xác thực chỉ từ thế hệ kết nối hiện tại.
   * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
   * @param generation Thế hệ socket dùng để đối chiếu thao tác và phản hồi.
   */
  handleAuthenticatedRequestFailure(error: unknown, generation: number): void {
    // Bước 1: Bỏ lỗi thuộc socket cũ; chuyển lỗi hiện tại sang xử lý phiên.
    if (generation === this.network.connectionGeneration) this.handleRequestFailure(error)
  }

  /**
   * @brief Bật kết nối chủ động và hủy lịch thử lại cũ.
   * @return Kết quả IPC của lần mở kết nối.
   */
  async connect(): Promise<IpcResult<ConnectionStatus>> {
    // Bước 1: Từ chối nếu controller đã dọn dẹp hoặc đang đăng xuất.
    if (this.disposed) return { ok: false, error: publicError(new RequestError('CONNECTION_CLOSED', '')) }
    if (this.loggingOut) return { ok: false, error: publicError(new RequestError('INVALID_STATE', '')) }
    // Bước 2: Bật kết nối, hủy lịch reconnect cũ và mở kết nối qua controller mạng.
    this.enabled = true
    this.reconnect.cancelReconnect()
    return this.openConnection()
  }

  /**
   * @brief Ngắt kết nối theo yêu cầu mà không xóa token đã lưu.
   * @return Kết quả IPC trạng thái ngắt kết nối.
   */
  disconnect(): IpcResult<ConnectionStatus> {
    // Bước 1: Tắt tự kết nối lại và hủy lịch thử lại.
    this.enabled = false
    this.reconnect.cancelReconnect(true)
    // Bước 2: Vô hiệu hóa tác vụ cũ, công bố chưa đăng nhập rồi đóng transport.
    this.invalidate()
    this.publish('unauthenticated')
    return this.connection.disconnect()
  }

  /**
   * @brief Gửi đăng ký tài khoản qua luồng tài khoản dùng chung.
   *
   * @par Luồng Client → Server — register() → REGISTER → handle_register() → service_register() → repo_register_user_tx()
   *
   * Main gửi qua sendAccountRequest(). Server băm mật khẩu trước khi tạo người dùng.
   *
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Kết quả tạo người dùng; đăng ký thành công không tự đăng nhập.
   */
  register(input: RequestPayloads['REGISTER']): Promise<IpcResult<User>> {
    // Bước 1: Chuyển REGISTER và dữ liệu đăng ký vào luồng kiểm tra/gửi tài khoản.
    return this.sendAccountRequest('REGISTER', input)
  }
  /**
   * @brief Đăng nhập và lưu thông tin khôi phục qua luồng dùng chung.
   *
   * @par Luồng Client → Server — login() → LOGIN → handle_login() → service_login() → repo_find_user_by_username_tx() → verify_credentials() → repo_find_user_by_id_tx() → repo_create_session_tx()
   *
   * Main gửi qua sendAccountRequest(). Server xác minh mật khẩu rồi đọc lại tài khoản trước khi cấp
   * phiên.
   *
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Kết quả IPC chứa hồ sơ người dùng hoặc lỗi.
   */
  login(input: RequestPayloads['LOGIN']): Promise<IpcResult<User>> {
    // Bước 1: Chuyển LOGIN vào luồng xác thực và lưu credentials ở Main.
    return this.sendAccountRequest('LOGIN', input)
  }
  /**
   * @brief Đọc hồ sơ của tài khoản đang đăng nhập.
   *
   * @par Luồng Client → Server — getProfile() → GET_PROFILE → handle_get_profile() → service_get_profile() → require_authenticated() → require_authenticated_tx() → repo_find_user_by_id_tx()
   *
   * Main gửi qua sendAccountRequest(). Server lấy ID từ phiên đã xác thực.
   *
   * @return Kết quả IPC với trường user.
   */
  getProfile(): Promise<IpcResult<ResponsePayloads['GET_PROFILE']>> {
    // Bước 1: Gọi GET_PROFILE và bọc hồ sơ trả về theo hợp đồng API.
    return this.sendAccountRequest('GET_PROFILE', {}).then(result => result.ok ? { ok: true, data: { user: result.data } } : result)
  }
  /**
   * @brief Cập nhật hồ sơ qua luồng kiểm tra phiên dùng chung.
   *
   * @par Luồng Client → Server — updateProfile() → UPDATE_PROFILE → handle_update_profile() → service_update_profile() → repo_update_profile_tx()
   *
   * Main gửi qua sendAccountRequest(). Server chỉ cập nhật tên hiển thị của người đang đăng nhập.
   *
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Kết quả IPC chứa hồ sơ sau cập nhật.
   */
  updateProfile(input: RequestPayloads['UPDATE_PROFILE']): Promise<IpcResult<ResponsePayloads['UPDATE_PROFILE']>> {
    // Bước 1: Gọi UPDATE_PROFILE rồi bọc dữ liệu user cho Renderer.
    return this.sendAccountRequest('UPDATE_PROFILE', input).then(result => result.ok ? { ok: true, data: { user: result.data } } : result)
  }

  /**
   * @brief Đăng xuất cục bộ và thử thu hồi phiên trên đúng kết nối đã xác nhận.
   *
   * @par Luồng Client → Server — logout() → LOGOUT → handle_logout() → service_logout() → repo_check_bound_session_tx() → repo_revoke_session_tx()
   *
   * Chỉ gửi LOGOUT khi còn đúng kết nối đã xác nhận phiên. Xóa thông tin cục bộ là bước riêng.
   *
   * @return Kết quả IPC; lỗi nêu rõ khi chưa xác nhận thu hồi phiên với server.
   */
  async logout(): Promise<IpcResult<ResponsePayloads['LOGOUT']>> {
    // Bước 1: Ngăn đăng xuất lặp và xác định server/phiên thực sự cần thu hồi.
    if (this.disposed) return { ok: false, error: publicError(new RequestError('CONNECTION_CLOSED', '')) }
    if (this.loggingOut) return { ok: false, error: publicError(new RequestError('INVALID_STATE', '')) }
    this.loggingOut = true
    const session = this.confirmedSession
    const generation = this.network.connectionGeneration
    const online = this.network.state === 'connected' && session?.generation === generation
      && session.identity === this.connection.getServerIdentity()
    const identity = online ? session!.identity : this.logoutServerIdentity()
    // Bước 2: Tắt reconnect, vô hiệu hóa tác vụ cũ và xóa trạng thái đăng nhập trên UI.
    this.enabled = false
    this.reconnect.cancelReconnect(true)
    this.invalidate()
    this.publish('unauthenticated')
    try {
      /**
       * @brief Gửi LOGOUT chỉ khi socket vẫn gắn với phiên đã xác nhận.
       * @return Promise chờ phản hồi thu hồi phiên; ném lỗi nếu kết nối đã đổi.
       */
      const revoke = async (): Promise<void> => {
        // Bước 1: Kiểm tra trạng thái online, generation và server identity trước khi gửi.
        // Nếu socket hoặc máy chủ đã đổi, không gửi LOGOUT vì có thể thu hồi nhầm phiên vừa đăng nhập.
        if (!online || this.network.state !== 'connected' || generation !== this.network.connectionGeneration
          || identity !== this.connection.getServerIdentity()) throw new RequestError('CONNECTION_CLOSED', '')
        // Bước 2: Gửi LOGOUT để server thu hồi phiên trên kết nối này.
        await this.network.sendRequest('LOGOUT', {})
      }
      // Bước 3: Chờ cả xóa credentials và LOGOUT; không coi mất kết nối là đã thu hồi phiên.
      const [cleared, revoked] = await Promise.allSettled([this.clearCredentials(identity), revoke()])
      // Chờ cả hai thao tác kết thúc rồi ưu tiên báo lỗi xóa cục bộ nếu cả hai cùng thất bại.
      if (cleared.status === 'rejected') throw cleared.reason
      if (revoked.status === 'rejected') throw revoked.reason
      return { ok: true, data: {} }
    } catch (error) {
      const failure = publicError(error)
      // Mất kết nối không chứng minh server đã thu hồi phiên, dù client đã đăng xuất cục bộ.
      if (failure.code === 'CONNECTION_CLOSED') {
        failure.message = 'Đã đăng xuất trên máy này. Chưa thể xác nhận đăng xuất với máy chủ vì mất kết nối.'
      }
      return { ok: false, error: failure }
    } finally {
      // Bước 4: Gỡ khóa đăng xuất và chỉ đóng thế hệ kết nối đã tham gia thao tác.
      this.loggingOut = false
      if (generation === this.network.connectionGeneration) this.connection.disconnect()
    }
  }

  /**
   * @brief Dọn controller tài khoản khi ứng dụng kết thúc.
   */
  dispose(): void {
    // Bước 1: Đánh dấu đã đóng, hủy reconnect và vô hiệu hóa thao tác đang chạy.
    this.disposed = true
    this.enabled = false
    this.reconnect.cancelReconnect(true)
    this.invalidate()
    // Bước 2: Gỡ sự kiện, xóa listener/hook, hủy timer phiên và dọn kho phiên.
    for (const unsubscribe of this.unsubscribe) unsubscribe()
    this.listeners.clear()
    this.recovery.clear()
    this.setCredentials(null)
    void this.store.dispose()
  }

  /**
   * @brief Thực hiện REGISTER, LOGIN hoặc đọc/cập nhật hồ sơ với kiểm tra phiên.
   * @param action Tên thao tác được phép gửi theo giao thức.
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   * @return Kết quả IPC chứa hồ sơ; lỗi cũ không được áp dụng sang phiên mới.
   */
  private async sendAccountRequest<A extends AccountAction>(action: A, input: RequestPayloads[A]): Promise<IpcResult<User>> {
    // Bước 1: Kiểm tra payload, trạng thái kết nối và điều kiện đã/chưa đăng nhập theo action.
    if (!requestChecks[action](input)) return { ok: false, error: publicError(new RequestError('INVALID_PAYLOAD', '')) }
    if (this.disposed || this.loggingOut || this.busy || this.network.state !== 'connected' || !this.identity) {
      return { ok: false, error: publicError(new RequestError('INVALID_STATE', '')) }
    }
    // Đăng nhập và đăng ký chỉ dành cho trạng thái chưa xác thực. Đọc và sửa hồ sơ yêu cầu điều ngược lại.
    if ((action === 'LOGIN' || action === 'REGISTER') && this.state.status !== 'unauthenticated') {
      return { ok: false, error: publicError(new RequestError('ALREADY_AUTHENTICATED', '')) }
    }
    if ((action === 'GET_PROFILE' || action === 'UPDATE_PROFILE') && this.state.status !== 'authenticated') {
      return { ok: false, error: publicError(new RequestError('AUTH_REQUIRED', '')) }
    }
    // Bước 2: Chụp epoch, generation, server identity và khóa thao tác tài khoản.
    const operation = this.operation()
    this.busy = operation
    try {
      // Bước 3: Gửi yêu cầu và kiểm tra phản hồi vẫn thuộc thao tác hiện tại.
      const response = await this.network.sendRequest(action, input)
      this.assertCurrent(operation)
      // Bước 4: Với LOGIN, xác nhận phiên và lưu token/hạn dùng trong kho của đúng server.
      if (action === 'LOGIN') {
        this.confirmedSession = { generation: operation.generation, identity: operation.identity }
        const session = (response as ResponsePayloads['LOGIN']).session
        // Không dùng token đã hết hạn ngay lúc nhận phản hồi, kể cả khi server trả về thành công.
        if (session.expires_at <= (this.network.serverTime ?? 0)) throw new RequestError('INVALID_SESSION', '')
        const credentials = { resume_token: session.resume_token, expires_at: session.expires_at }
        this.setCredentials(credentials)
        try { await this.store.saveSessionCredentials(operation.identity, credentials) } catch {
          // Chuyển lỗi lưu trữ thành mã IPC ổn định để không lộ chi tiết tệp hoặc thông tin phiên.
          throw new RequestError('SESSION_STORAGE_ERROR', '')
        }
        this.assertCurrent(operation)
      }
      // Bước 5: Công bố hồ sơ, đặt hạn phiên cho thao tác đã đăng nhập và trả kết quả.
      const user = userCopy(response.user)
      if (action !== 'REGISTER') {
        this.publish('authenticated', user)
        this.armExpiry()
        this.reconnect.cancelReconnect(true)
      }
      this.assertCurrent(operation)
      return { ok: true, data: user }
    } catch (error) {
      // Bước 6: Xử lý lỗi trên phiên hiện tại và luôn giải phóng khóa của đúng thao tác.
      if (this.isCurrent(operation)) this.handleRequestFailure(error)
      return { ok: false, error: publicError(error) }
    } finally {
      if (this.busy === operation) this.busy = null
    }
  }

  /**
   * @brief Đọc credentials của server mới kết nối trước khi khôi phục phiên.
   * @return Promise hoàn tất việc đọc kho; khôi phục phiên được khởi chạy riêng nếu có token.
   */
  private async connected(): Promise<void> {
    // Bước 1: Bỏ kết nối đã bị người dùng tắt và vô hiệu hóa thao tác trước đó.
    if (!this.enabled) return
    this.invalidate()
    // Bước 2: Đồng bộ định danh server; không dùng credentials của endpoint khác.
    const identity = this.connection.getServerIdentity()
    if (identity !== this.identity) this.setCredentials(null)
    this.identity = identity
    if (!this.identity) return
    const operation = this.operation()
    this.busy = operation
    // Bước 3: Công bố đang khôi phục và đọc kho phiên của server này.
    this.publish('restoring')
    let credentials: SessionCredentials | null = null
    // Nếu không đọc được token, giữ credentials bằng null để chuyển về màn hình đăng nhập.
    try { credentials = await this.store.loadSessionCredentials(this.identity) } catch {}
    // Bước 4: Bỏ dữ liệu đọc trễ nếu thế hệ kết nối đã thay đổi.
    if (!this.isCurrent(operation)) return
    this.setCredentials(credentials)
    this.busy = null
    // Bước 5: Nếu thiếu token thì chờ đăng nhập; nếu có thì gọi RESUME_SESSION.
    if (!this.credentials) {
      this.publish('unauthenticated')
      this.reconnect.cancelReconnect(true)
      return
    }
    this.publish('restoring')
    void this.resumeSession()
  }

  /**
   * @brief Khôi phục phiên bằng token còn hạn trên kết nối hiện tại.
   *
   * @par Luồng Client → Server — resumeSession() → RESUME_SESSION → handle_resume_session() → service_resume_session() → repo_lookup_valid_session_tx() → repo_find_user_by_id_tx() → finish_binding()
   *
   * Main tự gửi khi kết nối lại. Server kiểm tra phiên còn hạn trước khi gắn với kết nối mới.
   *
   * @return Promise hoàn tất xử lý khôi phục hoặc lập lịch thử lại khi lỗi tạm thời.
   */
  private async resumeSession(): Promise<void> {
    // Bước 1: Chỉ bắt đầu khi có server identity và credentials; chụp ngữ cảnh thao tác.
    if (!this.identity || !this.credentials) return
    const operation = this.operation(), credentials = { ...this.credentials }
    this.busy = operation
    try {
      // Bước 2: Kiểm tra hạn dùng, gửi RESUME_SESSION và đối chiếu phản hồi với ngữ cảnh.
      // Nếu đã hết hạn theo giờ server, kết thúc phiên tại máy thay vì gửi token cũ.
      if (credentials.expires_at <= (this.network.serverTime ?? 0)) throw new RequestError('INVALID_SESSION', '')
      const response = await this.network.sendRequest('RESUME_SESSION', { resume_token: credentials.resume_token })
      this.assertCurrent(operation)
      this.confirmedSession = { generation: operation.generation, identity: operation.identity }
      // Khôi phục chỉ gắn lại phiên. Hạn dùng thay đổi là phản hồi sai giao thức, không được tự gia hạn.
      if (response.session.expires_at !== credentials.expires_at) throw new RequestError('PROTOCOL_ERROR', '')
      // Bước 3: Công bố người dùng, đặt timer phiên rồi đồng bộ lại dữ liệu tính năng.
      this.publish('authenticated', response.user)
      this.armExpiry()
      this.reconnect.cancelReconnect(true)
      this.busy = null
      // Mỗi tính năng tự xử lý lỗi đọc lại dữ liệu, phiên đăng nhập vẫn hợp lệ.
      for (const hook of [...this.recovery]) {
        if (!this.isCurrent(operation) || this.state.status !== 'authenticated') break
        try { await hook() } catch { /* Lỗi của một hook không chặn các hook tiếp theo. */ }
      }
      // Giữ một lượt chờ như khi gọi hàm async riêng, kể cả khi không có hook.
      await Promise.resolve()
    } catch (error) {
      // Bước 4: Bỏ lỗi cũ; reconnect với lỗi tạm thời, còn lỗi phiên thì ngừng khôi phục.
      if (!this.isCurrent(operation)) return
      if (error instanceof RequestError && (retryable.has(error.code) || error.outcomeUnknown)) {
        this.connection.disconnect()
        this.scheduleReconnect()
      } else {
        this.handleRequestFailure(error)
        if (this.network.state === 'connected') this.disconnect()
      }
    } finally {
      if (this.busy === operation) this.busy = null
    }
  }

  /**
   * @brief Cập nhật trạng thái tài khoản khi transport ngắt.
   * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
   */
  private disconnected(error?: RequestError): void {
    // Bước 1: Vô hiệu hóa tác vụ cũ và chọn trạng thái restoring khi còn credentials.
    this.invalidate()
    this.publish(this.credentials && this.enabled ? 'restoring' : 'unauthenticated')
    // Bước 2: Chỉ thử lại lỗi tạm thời được cho phép; còn lại dừng tự khôi phục.
    if (this.enabled && error && retryable.has(error.code)) this.scheduleReconnect()
    else if (this.enabled) {
      this.enabled = false
      this.reconnect.cancelReconnect()
      this.publish('unauthenticated')
    }
  }

  /**
   * @brief Đặt một lượt kết nối lại nếu người dùng vẫn cho phép.
   */
  private scheduleReconnect(): void {
    // Bước 1: Không lập lịch khi đã dừng hoặc dọn controller.
    if (!this.enabled || this.disposed) return
    // Bước 2: Công bố reconnecting và đặt tác vụ kiểm tra lại điều kiện trước khi mở kết nối.
    this.connection.setReconnecting()
    this.reconnect.scheduleReconnect(async () => {
      if (!this.enabled || this.disposed) return
      await this.openConnection()
    })
  }

  /**
   * @brief Mở kết nối và phân loại lỗi để quyết định thử lại.
   * @return Kết quả IPC do ConnectionController trả về.
   */
  private async openConnection(): Promise<IpcResult<ConnectionStatus>> {
    // Bước 1: Tăng số lượt mở rồi chờ kết quả kết nối.
    const opening = ++this.opening
    const result = await this.connection.connect()
    // Bước 2: Chỉ xử lý lỗi của lượt mở mới nhất; thử lại lỗi tạm thời, dừng với lỗi cấu hình/TLS.
    if (!result.ok && opening === this.opening && this.enabled && this.network.state === 'disconnected') {
      // Chỉ thử lại lỗi tạm thời. Với lỗi cấu hình, dừng lịch để người dùng sửa địa chỉ trước.
      if (retryable.has(result.error.code)) this.scheduleReconnect()
      else {
        this.enabled = false
        this.reconnect.cancelReconnect()
        this.publish('unauthenticated')
      }
    }
    // Bước 3: Trả kết quả kết nối cho bên gọi.
    return result
  }

  /**
   * @brief Chuyển lỗi request xác thực thành hành động xử lý phiên.
   * @param error Lỗi cần phân loại, xử lý hoặc thông báo.
   */
  private handleRequestFailure(error: unknown): void {
    // Bước 1: Bỏ lỗi ngoài RequestError.
    if (!(error instanceof RequestError)) return
    // Bước 2: Kết thúc phiên không hợp lệ; ngắt để đối chiếu lại khi kết quả chưa rõ hoặc kho phiên lỗi.
    if (error.code === 'INVALID_SESSION') this.endSession(true)
    else if (error.outcomeUnknown || error.code === 'AUTH_REQUIRED' || error.code === 'SESSION_STORAGE_ERROR') {
      this.connection.disconnect()
    }
  }

  /**
   * @brief Kết thúc phiên và tùy chọn xóa credentials đã lưu.
   * @param clear Có xóa credentials đã lưu khi kết thúc phiên hay không.
   */
  private endSession(clear: boolean): void {
    // Bước 1: Bỏ nếu đã đóng; tắt reconnect và vô hiệu hóa tác vụ còn chạy.
    if (this.disposed) return
    this.enabled = false
    this.reconnect.cancelReconnect(true)
    this.invalidate()
    // Bước 2: Xóa credentials khi được yêu cầu, công bố chưa đăng nhập và ngắt kết nối.
    if (clear) {
      // Dọn token ở nền. Lỗi lưu trữ không được ngăn Main công bố trạng thái đã đăng xuất.
      void this.clearCredentials().catch(() => {})
    }
    this.publish('unauthenticated')
    this.connection.disconnect()
  }

  /**
   * @brief Chọn đúng định danh server cần xóa phiên khi đăng xuất.
   * @return Identity của endpoint đã thử, cấu hình hiện tại hoặc identity đang giữ; có thể null.
   */
  private logoutServerIdentity(): string | null {
    // Bước 1: Ưu tiên server đã thực sự thử kết nối.
    const attempted = this.connection.getAttemptedServerIdentity()
    if (attempted) return attempted
    // Bước 2: Nếu chưa thử, dùng cấu hình hoặc identity cũ khi không đọc được cấu hình.
    try { return this.connection.getConfiguredServerIdentity() ?? this.identity } catch { return this.identity }
  }

  /**
   * @brief Xóa credentials khỏi bộ nhớ và kho của một server.
   * @param identity Định danh server dùng phân vùng thông tin khôi phục phiên.
   * @return Promise hoàn tất việc xóa; ném SESSION_STORAGE_ERROR nếu kho không xóa được.
   */
  private async clearCredentials(identity: string | null = this.identity): Promise<void> {
    // Bước 1: Bỏ token/timer đang giữ trong bộ nhớ.
    this.setCredentials(null)
    // Bước 2: Xóa kho theo identity nếu có và chuẩn hóa lỗi lưu trữ.
    if (identity) {
      // Không báo đã xóa phiên nếu kho lưu trữ từ chối thao tác.
      try { await this.store.clearSessionCredentials(identity) } catch { throw new RequestError('SESSION_STORAGE_ERROR', '') }
    }
  }

  /**
   * @brief Chụp dấu nhận diện của một thao tác tài khoản.
   * @return Epoch, thế hệ kết nối và server identity tại lúc gọi.
   */
  private operation(): Operation {
    // Bước 1: Ghi lại các mốc dùng để loại phản hồi trả về sau khi phiên hoặc kết nối đổi.
    return { epoch: this.epoch, generation: this.network.connectionGeneration, identity: this.identity! }
  }

  /**
   * @brief Kiểm tra thao tác còn thuộc phiên và socket hiện tại.
   * @param operation Thao tác hoặc ngữ cảnh được kiểm tra theo hợp đồng của hàm.
   * @return true khi controller còn sống, epoch/identity/generation khớp và transport connected.
   */
  private isCurrent(operation: Operation): boolean {
    // Bước 1: Đối chiếu vòng đời controller, epoch, server identity, generation và trạng thái kết nối.
    return !this.disposed && operation.epoch === this.epoch && operation.identity === this.identity
      && operation.generation === this.network.connectionGeneration && this.network.state === 'connected'
  }

  /**
   * @brief Dừng thao tác nếu ngữ cảnh xác thực đã đổi.
   * @param operation Thao tác hoặc ngữ cảnh được kiểm tra theo hợp đồng của hàm.
   */
  private assertCurrent(operation: Operation): void {
    // Bước 1: Ném CONNECTION_CLOSED khi phản hồi không còn thuộc thao tác hiện tại.
    // Không dùng phản hồi cũ để ghi đè tài khoản vừa đăng nhập hoặc cập nhật phiên của máy chủ khác.
    if (!this.isCurrent(operation)) throw new RequestError('CONNECTION_CLOSED', '')
  }

  /**
   * @brief Vô hiệu hóa thao tác cũ và xác nhận phiên gắn socket.
   */
  private invalidate(): void {
    // Bước 1: Tăng epoch để mọi phản hồi cũ không còn hợp lệ.
    ++this.epoch
    // Bước 2: Bỏ khóa thao tác cũ và mốc phiên đã xác nhận trên kết nối.
    this.busy = null
    this.confirmedSession = null
  }

  /**
   * @brief Cập nhật credentials trong bộ nhớ và lịch hết hạn.
   * @param credentials Token khôi phục và thời điểm hết hạn, hoặc null để xóa khỏi bộ nhớ.
   */
  private setCredentials(credentials: SessionCredentials | null): void {
    // Bước 1: Khi token/hạn thay đổi, hủy timer và deadline trước đó.
    if (!credentials || credentials.resume_token !== this.credentials?.resume_token
      || credentials.expires_at !== this.credentials?.expires_at) {
      clearTimeout(this.expiryTimer)
      this.expiryTimer = undefined
      this.expiryDeadline = null
    }
    // Bước 2: Ghi credentials mới và đặt lại timer nếu còn phiên.
    this.credentials = credentials
    if (credentials) this.armExpiry()
  }

  /**
   * @brief Lập lịch kết thúc phiên dựa trên giờ server và đồng hồ đơn điệu.
   */
  private armExpiry(): void {
    // Bước 1: Hủy timer cũ và dừng nếu không có credentials.
    clearTimeout(this.expiryTimer)
    this.expiryTimer = undefined
    if (!this.credentials) return
    // Bước 2: Quy đổi hạn server sang performance.now; không kéo dài deadline đã biết.
    const serverTime = this.network.serverTime
    if (serverTime !== null) {
      const deadline = performance.now() + Math.max(0, this.credentials.expires_at - serverTime) * 1000
      this.expiryDeadline = Math.min(this.expiryDeadline ?? Infinity, deadline)
    }
    // Bước 3: Chỉ đặt timer khi có deadline; khi đến hạn thì xóa/kết thúc đúng phiên.
    if (this.expiryDeadline === null) return
    this.expiryTimer = setTimeout(() => {
      if (this.expiryDeadline === null || performance.now() < this.expiryDeadline) {
        this.armExpiry()
        return
      }
      const attempted = this.connection.getAttemptedServerIdentity()
      if (attempted && attempted !== this.identity) {
        // Máy chủ đã đổi nên chỉ dọn phiên cũ. Dù dọn thất bại cũng không ngắt kết nối mới.
        void this.clearCredentials().catch(() => {})
        this.publish('unauthenticated')
      } else this.endSession(true)
    }, Math.min(2147483647, Math.max(0, this.expiryDeadline - performance.now())))
  }

  /**
   * @brief Công bố bản sao trạng thái đăng nhập tới các listener.
   * @param status Trạng thái mới cần công bố cho các listener.
   * @param user Hồ sơ người dùng cần sao chép hoặc công bố.
   */
  private publish(status: AuthState['status'], user: User | null = null): void {
    // Bước 1: Lưu trạng thái và sao chép hồ sơ công khai.
    this.state = { status, user: user ? userCopy(user) : null }
    // Bước 2: Thông báo từng listener, cô lập lỗi để listener khác vẫn được chạy.
    for (const listener of [...this.listeners]) {
      // Một listener lỗi không được chặn những listener còn lại nhận trạng thái đăng nhập.
      try { listener(this.getAuthState()) } catch {}
    }
  }
}
