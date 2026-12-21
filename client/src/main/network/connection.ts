import type { ConnectionConfig } from '../config'
import type { ConnectionStatus, IpcResult, Unsubscribe } from '../../shared/ipc'
import type { AppError } from '../../shared/errors'
import type { TcpClient } from './tcp-client'
import { RequestError } from './request'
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
    if (!this.disposed && this.status.state === 'disconnected') this.publish({ state: 'reconnecting', message: this.status.message })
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
