import type { AppError } from '../../shared/errors'
import { performance } from 'node:perf_hooks'
import type { AuthState, ConnectionStatus, IpcResult, Unsubscribe } from '../../shared/ipc'
import type { SessionCredentials, User } from '../../shared/models'
import type { RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import type { ConnectionController } from '../network/connection'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request'
import { ReconnectScheduler } from '../network/reconnect'
import { requestChecks } from '../network/wireValidation'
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

function userCopy(user: User): User {
  return { id: user.id, username: user.username, display_name: user.display_name, role: user.role }
}

function publicError(error: unknown): AppError {
  const code = error instanceof RequestError && error.outcomeUnknown ? 'OUTCOME_UNKNOWN'
    : error instanceof RequestError && Object.hasOwn(messages, error.code) ? error.code : 'INTERNAL_ERROR'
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

  constructor(private readonly network: TcpClient, private readonly connection: ConnectionController,
    private readonly store: SessionStore) {
    try {
      this.identity = connection.getConfiguredServerIdentity()
    } catch { this.credentials = null }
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

  getAuthState(): AuthState {
    return { status: this.state.status, user: this.state.user ? userCopy(this.state.user) : null }
  }

  onAuthState(listener: (state: AuthState) => void): Unsubscribe {
    this.listeners.add(listener)
    return () => { this.listeners.delete(listener) }
  }

  registerRecoveryHook(hook: Recovery): Unsubscribe {
    this.recovery.add(hook)
    return () => { this.recovery.delete(hook) }
  }

  handleAuthenticatedRequestFailure(error: unknown, generation: number): void {
    if (generation === this.network.connectionGeneration) this.handleRequestFailure(error)
  }

  async connect(): Promise<IpcResult<ConnectionStatus>> {
    if (this.disposed) return { ok: false, error: publicError(new RequestError('CONNECTION_CLOSED', '')) }
    if (this.loggingOut) return { ok: false, error: publicError(new RequestError('INVALID_STATE', '')) }
    this.enabled = true
    this.reconnect.cancelReconnect()
    return this.openConnection()
  }

  disconnect(): IpcResult<ConnectionStatus> {
    this.enabled = false
    this.reconnect.cancelReconnect(true)
    this.invalidate()
    this.publish('unauthenticated')
    return this.connection.disconnect()
  }

  register(input: RequestPayloads['REGISTER']): Promise<IpcResult<User>> { return this.account('REGISTER', input) }
  login(input: RequestPayloads['LOGIN']): Promise<IpcResult<User>> { return this.account('LOGIN', input) }
  getProfile(): Promise<IpcResult<ResponsePayloads['GET_PROFILE']>> {
    return this.account('GET_PROFILE', {}).then(result => result.ok ? { ok: true, data: { user: result.data } } : result)
  }
  updateProfile(input: RequestPayloads['UPDATE_PROFILE']): Promise<IpcResult<ResponsePayloads['UPDATE_PROFILE']>> {
    return this.account('UPDATE_PROFILE', input).then(result => result.ok ? { ok: true, data: { user: result.data } } : result)
  }

  async logout(): Promise<IpcResult<ResponsePayloads['LOGOUT']>> {
    if (this.disposed) return { ok: false, error: publicError(new RequestError('CONNECTION_CLOSED', '')) }
    if (this.loggingOut) return { ok: false, error: publicError(new RequestError('INVALID_STATE', '')) }
    this.loggingOut = true
    const session = this.confirmedSession
    const generation = this.network.connectionGeneration
    const online = this.network.state === 'connected' && session?.generation === generation
      && session.identity === this.connection.getServerIdentity()
    const identity = online ? session!.identity : this.logoutServerIdentity()
    this.enabled = false
    this.reconnect.cancelReconnect(true)
    this.invalidate()
    this.publish('unauthenticated')
    try {
      const revoke = async (): Promise<void> => {
        if (!online || this.network.state !== 'connected' || generation !== this.network.connectionGeneration
          || identity !== this.connection.getServerIdentity()) throw new RequestError('CONNECTION_CLOSED', '')
        await this.network.sendRequest('LOGOUT', {})
      }
      const [cleared, revoked] = await Promise.allSettled([this.clearCredentials(identity), revoke()])
      if (cleared.status === 'rejected') throw cleared.reason
      if (revoked.status === 'rejected') throw revoked.reason
      return { ok: true, data: {} }
    } catch (error) {
      const failure = publicError(error)
      if (failure.code === 'CONNECTION_CLOSED') {
        failure.message = 'Đã đăng xuất trên máy này. Chưa thể xác nhận đăng xuất với máy chủ vì mất kết nối.'
      }
      return { ok: false, error: failure }
    } finally {
      this.loggingOut = false
      if (generation === this.network.connectionGeneration) this.connection.disconnect()
    }
  }

  dispose(): void {
    this.disposed = true
    this.enabled = false
    this.reconnect.cancelReconnect(true)
    this.invalidate()
    for (const unsubscribe of this.unsubscribe) unsubscribe()
    this.listeners.clear()
    this.recovery.clear()
    this.setCredentials(null)
    void this.store.dispose()
  }

  private async account<A extends AccountAction>(action: A, input: RequestPayloads[A]): Promise<IpcResult<User>> {
    if (!requestChecks[action](input)) return { ok: false, error: publicError(new RequestError('INVALID_PAYLOAD', '')) }
    if (this.disposed || this.loggingOut || this.busy || this.network.state !== 'connected' || !this.identity) {
      return { ok: false, error: publicError(new RequestError('INVALID_STATE', '')) }
    }
    if ((action === 'LOGIN' || action === 'REGISTER') && this.state.status !== 'unauthenticated') {
      return { ok: false, error: publicError(new RequestError('ALREADY_AUTHENTICATED', '')) }
    }
    if ((action === 'GET_PROFILE' || action === 'UPDATE_PROFILE') && this.state.status !== 'authenticated') {
      return { ok: false, error: publicError(new RequestError('AUTH_REQUIRED', '')) }
    }
    const operation = this.operation()
    this.busy = operation
    try {
      const response = await this.network.sendRequest(action, input)
      this.assertCurrent(operation)
      if (action === 'LOGIN') {
        this.confirmedSession = { generation: operation.generation, identity: operation.identity }
        const session = (response as ResponsePayloads['LOGIN']).session
        if (session.expires_at <= (this.network.serverTime ?? 0)) throw new RequestError('INVALID_SESSION', '')
        const credentials = { resume_token: session.resume_token, expires_at: session.expires_at }
        this.setCredentials(credentials)
        try { await this.store.saveSessionCredentials(operation.identity, credentials) } catch {
          throw new RequestError('SESSION_STORAGE_ERROR', '')
        }
        this.assertCurrent(operation)
      }
      const user = userCopy(response.user)
      if (action !== 'REGISTER') {
        this.publish('authenticated', user)
        this.armExpiry()
        this.reconnect.cancelReconnect(true)
      }
      this.assertCurrent(operation)
      return { ok: true, data: user }
    } catch (error) {
      if (this.isCurrent(operation)) this.handleRequestFailure(error)
      return { ok: false, error: publicError(error) }
    } finally {
      if (this.busy === operation) this.busy = null
    }
  }

  private async connected(): Promise<void> {
    if (!this.enabled) return
    this.invalidate()
    const identity = this.connection.getServerIdentity()
    if (identity !== this.identity) this.setCredentials(null)
    this.identity = identity
    if (!this.identity) return
    const operation = this.operation()
    this.busy = operation
    this.publish('restoring')
    let credentials: SessionCredentials | null = null
    try { credentials = await this.store.loadSessionCredentials(this.identity) } catch {}
    if (!this.isCurrent(operation)) return
    this.setCredentials(credentials)
    this.busy = null
    if (!this.credentials) {
      this.publish('unauthenticated')
      this.reconnect.cancelReconnect(true)
      return
    }
    this.publish('restoring')
    void this.resumeSession()
  }

  private async resumeSession(): Promise<void> {
    if (!this.identity || !this.credentials) return
    const operation = this.operation(), credentials = { ...this.credentials }
    this.busy = operation
    try {
      if (credentials.expires_at <= (this.network.serverTime ?? 0)) throw new RequestError('INVALID_SESSION', '')
      const response = await this.network.sendRequest('RESUME_SESSION', { resume_token: credentials.resume_token })
      this.assertCurrent(operation)
      this.confirmedSession = { generation: operation.generation, identity: operation.identity }
      if (response.session.expires_at !== credentials.expires_at) throw new RequestError('PROTOCOL_ERROR', '')
      this.publish('authenticated', response.user)
      this.armExpiry()
      this.reconnect.cancelReconnect(true)
      this.busy = null
      await this.recoverAuthenticatedState(operation)
    } catch (error) {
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

  private async recoverAuthenticatedState(operation: Operation): Promise<void> {
    for (const hook of [...this.recovery]) {
      if (!this.isCurrent(operation) || this.state.status !== 'authenticated') return
      try { await hook() } catch { /* A feature retries its own read; auth remains valid. */ }
    }
  }

  private disconnected(error?: RequestError): void {
    this.invalidate()
    this.publish(this.credentials && this.enabled ? 'restoring' : 'unauthenticated')
    if (this.enabled && error && retryable.has(error.code)) this.scheduleReconnect()
    else if (this.enabled) {
      this.enabled = false
      this.reconnect.cancelReconnect()
      this.publish('unauthenticated')
    }
  }

  private scheduleReconnect(): void {
    if (!this.enabled || this.disposed) return
    this.connection.setReconnecting()
    this.reconnect.scheduleReconnect(async () => {
      if (!this.enabled || this.disposed) return
      await this.openConnection()
    })
  }

  private async openConnection(): Promise<IpcResult<ConnectionStatus>> {
    const opening = ++this.opening
    const result = await this.connection.connect()
    if (!result.ok && opening === this.opening && this.enabled && this.network.state === 'disconnected') {
      if (retryable.has(result.error.code)) this.scheduleReconnect()
      else {
        this.enabled = false
        this.reconnect.cancelReconnect()
        this.publish('unauthenticated')
      }
    }
    return result
  }

  private handleRequestFailure(error: unknown): void {
    if (!(error instanceof RequestError)) return
    if (error.code === 'INVALID_SESSION') this.endSession(true)
    else if (error.outcomeUnknown || error.code === 'AUTH_REQUIRED' || error.code === 'SESSION_STORAGE_ERROR') {
      this.connection.disconnect()
    }
  }

  private endSession(clear: boolean): void {
    if (this.disposed) return
    this.enabled = false
    this.reconnect.cancelReconnect(true)
    this.invalidate()
    if (clear) {
      void this.clearCredentials().catch(() => {})
    }
    this.publish('unauthenticated')
    this.connection.disconnect()
  }

  private logoutServerIdentity(): string | null {
    const attempted = this.connection.getAttemptedServerIdentity()
    if (attempted) return attempted
    try { return this.connection.getConfiguredServerIdentity() ?? this.identity } catch { return this.identity }
  }

  private async clearCredentials(identity: string | null = this.identity): Promise<void> {
    this.setCredentials(null)
    if (identity) {
      try { await this.store.clearSessionCredentials(identity) } catch { throw new RequestError('SESSION_STORAGE_ERROR', '') }
    }
  }

  private operation(): Operation {
    return { epoch: this.epoch, generation: this.network.connectionGeneration, identity: this.identity! }
  }

  private isCurrent(operation: Operation): boolean {
    return !this.disposed && operation.epoch === this.epoch && operation.identity === this.identity
      && operation.generation === this.network.connectionGeneration && this.network.state === 'connected'
  }

  private assertCurrent(operation: Operation): void {
    if (!this.isCurrent(operation)) throw new RequestError('CONNECTION_CLOSED', '')
  }

  private invalidate(): void {
    ++this.epoch
    this.busy = null
    this.confirmedSession = null
  }

  private setCredentials(credentials: SessionCredentials | null): void {
    if (!credentials || credentials.resume_token !== this.credentials?.resume_token
      || credentials.expires_at !== this.credentials?.expires_at) {
      clearTimeout(this.expiryTimer)
      this.expiryTimer = undefined
      this.expiryDeadline = null
    }
    this.credentials = credentials
    if (credentials) this.armExpiry()
  }

  private armExpiry(): void {
    clearTimeout(this.expiryTimer)
    this.expiryTimer = undefined
    if (!this.credentials) return
    const serverTime = this.network.serverTime
    if (serverTime !== null) {
      const deadline = performance.now() + Math.max(0, this.credentials.expires_at - serverTime) * 1000
      this.expiryDeadline = Math.min(this.expiryDeadline ?? Infinity, deadline)
    }
    if (this.expiryDeadline === null) return
    this.expiryTimer = setTimeout(() => {
      if (this.expiryDeadline === null || performance.now() < this.expiryDeadline) {
        this.armExpiry()
        return
      }
      const attempted = this.connection.getAttemptedServerIdentity()
      if (attempted && attempted !== this.identity) {
        void this.clearCredentials().catch(() => {})
        this.publish('unauthenticated')
      } else this.endSession(true)
    }, Math.min(2147483647, Math.max(0, this.expiryDeadline - performance.now())))
  }

  private publish(status: AuthState['status'], user: User | null = null): void {
    this.state = { status, user: user ? userCopy(user) : null }
    for (const listener of [...this.listeners]) {
      try { listener(this.getAuthState()) } catch {}
    }
  }
}
