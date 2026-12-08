import type { ConnectionConfig } from '../config'
import type { ConnectionStatus, IpcResult, Unsubscribe } from '../../shared/ipc'
import type { AppError } from '../../shared/errors'
import type { TcpClient } from './tcp-client'
import { RequestError } from './request'
import { serverIdentity } from '../auth/session-store'

const messages: Record<string, string> = {
  CONFIGURATION_ERROR: 'Chưa có cấu hình kết nối hợp lệ. Hãy kiểm tra file .env của ứng dụng.',
  TLS_ERROR: 'Không thể thiết lập kết nối bảo mật TLS. Hãy kiểm tra chứng chỉ và cấu hình TLS của server.',
  CONNECT_TIMEOUT: 'Kết nối quá thời gian chờ. Hãy kiểm tra server và mạng rồi thử lại.',
  REQUEST_TIMEOUT: 'Server chưa phản hồi đúng hạn. Hãy thử kết nối lại.',
  CONNECTION_ERROR: 'Không thể kết nối tới server. Hãy kiểm tra mạng và server.',
  CONNECTION_CLOSED: 'Kết nối đã đóng.',
  FRAME_TIMEOUT: 'Nhận dữ liệu quá thời gian chờ. Kết nối đã đóng.',
  PROTOCOL_ERROR: 'Dữ liệu từ server không hợp lệ. Kết nối đã đóng.',
  UNSUPPORTED_VERSION: 'Phiên bản giao thức không tương thích với server.',
  QUEUE_OVERFLOW: 'Hàng đợi gửi đã đầy. Hãy thử kết nối lại.',
  REQUEST_LIMIT: 'Đã đạt giới hạn yêu cầu đang theo dõi. Hãy thử kết nối lại.',
}

function publicError(error: unknown): AppError {
  const code = error instanceof RequestError && Object.hasOwn(messages, error.code) ? error.code : 'CONNECTION_ERROR'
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

  constructor(private readonly network: Pick<TcpClient, 'connectTransport' | 'disconnectTransport' | 'subscribeStatus'>,
    private readonly loadConfig: () => ConnectionConfig | null) {
    this.unsubscribe = network.subscribeStatus((state, error) => {
      if (!this.stopping && !this.disposed) this.publish({ state, message: error ? publicError(error).message : null })
    })
  }

  getConnectionStatus(): ConnectionStatus { return { ...this.status } }

  getServerIdentity(): string | null {
    return this.status.state === 'connected' ? this.getAttemptedServerIdentity() : null
  }

  getAttemptedServerIdentity(): string | null {
    return this.activeConfig ? serverIdentity(this.activeConfig) : null
  }

  getConfiguredServerIdentity(): string | null {
    const config = this.loadConfig()
    return config ? serverIdentity(config) : null
  }

  setReconnecting(): void {
    if (!this.disposed && this.status.state === 'disconnected') this.publish({ state: 'reconnecting', message: null })
  }

  onConnectionStatus(listener: (status: ConnectionStatus) => void): Unsubscribe {
    this.listeners.add(listener)
    return () => { this.listeners.delete(listener) }
  }

  connect(): Promise<IpcResult<ConnectionStatus>> {
    if (this.disposed) return Promise.resolve({ ok: false, error: publicError(new RequestError('CONNECTION_CLOSED', '')) })
    if (this.pending) return this.pending
    if (this.status.state === 'connected') return Promise.resolve({ ok: true, data: this.getConnectionStatus() })
    this.activeConfig = null
    const operation = ++this.operation
    const pending = Promise.resolve().then(async (): Promise<IpcResult<ConnectionStatus>> => {
      try {
        if (operation !== this.operation) throw new RequestError('CONNECTION_CLOSED', '')
        const config = this.loadConfig()
        if (!config) throw new RequestError('CONFIGURATION_ERROR', '')
        this.activeConfig = { ...config, ca: config.ca && Buffer.from(config.ca) }
        await this.network.connectTransport(config)
        if (operation !== this.operation || this.status.state !== 'connected') throw new RequestError('CONNECTION_CLOSED', '')
        return { ok: true, data: this.getConnectionStatus() }
      } catch (error) {
        const safe = publicError(error)
        if (operation === this.operation && !this.disposed) this.publish({ state: 'disconnected', message: safe.message })
        return { ok: false, error: safe }
      } finally {
        if (operation === this.operation) this.pending = undefined
      }
    })
    this.pending = pending
    this.publish({ state: 'connecting', message: null })
    return pending
  }

  disconnect(): IpcResult<ConnectionStatus> {
    ++this.operation
    this.pending = undefined
    this.stopping = true
    try { this.network.disconnectTransport() } finally { this.stopping = false }
    this.publish({ state: 'disconnected', message: null })
    return { ok: true, data: this.getConnectionStatus() }
  }

  dispose(): void {
    this.disposed = true
    this.unsubscribe()
    this.disconnect()
    this.listeners.clear()
  }

  private publish(status: ConnectionStatus): void {
    if (status.state === this.status.state && status.message === this.status.message) return
    this.status = { ...status }
    for (const listener of [...this.listeners]) {
      try { listener(this.getConnectionStatus()) } catch { /* Keep other windows and cleanup independent. */ }
    }
  }
}
