import { isIP } from 'node:net'
import { performance } from 'node:perf_hooks'
import { checkServerIdentity, connect } from 'node:tls'
import type { TLSSocket } from 'node:tls'
import type { ConnectionConfig } from '../config'
import type { Action, EventName, RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { HEARTBEAT_INTERVAL_MS, MAX_SEND_QUEUE_BYTES, REQUEST_TIMEOUT_MS } from '../../shared/protocol'
import { FrameDecoder, parseServerMessage, ProtocolError } from './codec'
import { ProtocolEvents } from './events'
import type { EventListener } from './events'
import { RequestBroker, RequestError } from './request'
import type { RequestMetadata } from './request'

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

function transportError(error: unknown, secure = false): RequestError {
  const code = error && typeof error === 'object' && 'code' in error ? error.code : undefined
  if (secure && code === 'ERR_SSL_UNEXPECTED_EOF_WHILE_READING')
    return new RequestError('CONNECTION_CLOSED', 'Secure connection ended unexpectedly')
  if (typeof code === 'string' && (certificateErrors.has(code) || /^(ERR_TLS_|ERR_SSL_|ERR_OSSL_)/.test(code))) {
    return new RequestError('TLS_ERROR', 'Cannot establish or maintain a verified TLS connection')
  }
  if (code === 'ETIMEDOUT' && !secure) return new RequestError('CONNECT_TIMEOUT', 'Connection timed out')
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

  constructor(private readonly hello: RequestPayloads['HELLO']) {}

  get state(): TransportState {
    return !this.transport ? 'disconnected' : this.transport.ready ? 'connected' : 'connecting'
  }

  get connectionGeneration(): number { return this.generation }

  get serverTime(): number | null {
    return this.state === 'connected' && this.serverClock
      ? this.serverClock.seconds + Math.floor((performance.now() - this.serverClock.received) / 1000) : null
  }

  subscribeStatus(listener: StatusListener): () => void {
    this.statusListeners.add(listener)
    return () => { this.statusListeners.delete(listener) }
  }

  private notifyStatus(error?: RequestError): void {
    for (const listener of [...this.statusListeners]) {
      try { listener(this.state, error) } catch { /* An observer cannot interrupt transport cleanup. */ }
    }
  }

  connectTransport(config: ConnectionConfig): Promise<ResponsePayloads['HELLO']> {
    if (this.transport) return Promise.reject(new RequestError('INVALID_STATE', 'Disconnect before connecting again'))
    const generation = ++this.generation
    this.serverClock = null
    return new Promise((resolve, reject) => {
      let socket: TLSSocket
      try {
        socket = connect({ host: config.host, port: config.port, ca: config.ca, minVersion: 'TLSv1.2',
          rejectUnauthorized: true, servername: isIP(config.serverName) ? undefined : config.serverName,
          checkServerIdentity: (_hostname, certificate) => checkServerIdentity(config.serverName, certificate) })
      } catch (error) {
        reject(transportError(error))
        return
      }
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
      socket.once('secureConnect', () => {
        if (!this.isCurrent(connection)) return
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
      socket.on('data', bytes => this.receive(connection, bytes))
      socket.on('drain', () => {
        if (!this.isCurrent(connection)) return
        connection.blocked = false
        this.flush(connection)
      })
      socket.on('error', error => {
        if (this.isCurrent(connection)) this.handleTransportFailure(transportError(error, connection.secure))
      })
      socket.once('end', () => {
        if (!this.isCurrent(connection)) return
        try { connection.decoder.finish() } catch {
          this.handleTransportFailure(new RequestError('CONNECTION_CLOSED', 'Connection ended during a frame'))
          return
        }
        this.handleTransportFailure(new RequestError('CONNECTION_CLOSED', 'Server closed the connection'))
      })
      socket.once('close', () => {
        if (this.isCurrent(connection)) this.handleTransportFailure(new RequestError('CONNECTION_CLOSED', 'Connection closed'))
      })
      this.notifyStatus()
    })
  }

  sendRequest<A extends Action>(action: A, payload: RequestPayloads[A]): Promise<ResponsePayloads[A]> {
    const connection = this.transport
    if (!connection?.ready || action === 'HELLO') {
      return Promise.reject(new RequestError('INVALID_STATE', 'A completed HELLO is required'))
    }
    return connection.broker.sendRequest(action, payload)
  }

  subscribeEvent<E extends EventName>(name: E, listener: EventListener<E>): () => void {
    return this.events.subscribeEvent(name, listener)
  }

  getUncertainRequests(): Readonly<RequestMetadata>[] {
    return [...this.uncertain.map(item => ({ ...item })), ...(this.transport?.broker.getUncertainRequests() ?? [])]
  }

  acknowledgeUncertainRequests(requests: readonly Readonly<RequestMetadata>[]): void {
    this.uncertain = this.uncertain.filter(item => !requests.some(request => request.requestId === item.requestId
      && request.generation === item.generation && request.action === item.action))
    this.transport?.broker.acknowledgeUncertainRequests(requests)
  }

  startHeartbeat(): void {
    const connection = this.transport
    if (!connection?.ready) return
    connection.heartbeatEnabled = true
    this.armHeartbeat(connection)
  }

  stopHeartbeat(): void {
    const connection = this.transport
    if (!connection) return
    connection.heartbeatEnabled = false
    clearTimeout(connection.heartbeatTimer)
    connection.heartbeatTimer = undefined
  }

  disconnectTransport(reason: 'user' | 'shutdown' = 'user'): void {
    this.handleTransportFailure(new RequestError('CONNECTION_CLOSED', reason === 'shutdown' ? 'Application is shutting down' : 'Client disconnected'))
  }

  handleTransportFailure(error: unknown): void {
    const connection = this.transport
    if (!connection) return
    const failure = error instanceof RequestError ? error : new RequestError(
      error instanceof ProtocolError ? 'PROTOCOL_ERROR' : 'CONNECTION_ERROR', 'Secure connection failed')
    this.stopHeartbeat()
    this.transport = null
    ++this.generation
    clearTimeout(connection.connectTimer)
    clearTimeout(connection.frameTimer)
    this.uncertain = this.uncertain.concat(connection.broker.close(failure)).slice(-MAX_UNCERTAIN_HISTORY)
    connection.decoder.reset()
    connection.queue = []
    connection.queuedBytes = 0
    connection.reject(failure)
    connection.socket.destroy()
    this.notifyStatus(failure)
  }

  dispose(): void { this.disconnectTransport('shutdown'); this.statusListeners.clear(); this.events.clear(); this.uncertain = [] }

  private isCurrent(connection: Transport): boolean {
    return this.transport === connection && this.generation === connection.generation
  }

  private performHello(connection: Transport): void {
    void connection.broker.sendRequest('HELLO', this.hello).then(hello => {
      if (!this.isCurrent(connection)) return
      this.startHeartbeat()
      connection.resolve(hello)
    }, error => {
      if (this.isCurrent(connection)) this.handleTransportFailure(error)
    })
  }

  private receive(connection: Transport, bytes: Buffer): void {
    if (!this.isCurrent(connection)) return
    try {
      if (!connection.secure) throw new ProtocolError('Application data received before verified TLS')
      let completed = 0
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
          if (!connection.ready) throw new ProtocolError('Event received before HELLO')
          this.events.handleEvent(message)
        }
        return this.isCurrent(connection)
      })
      if (!this.isCurrent(connection)) return
      if (completed > 0 || !connection.decoder.hasPending) {
        clearTimeout(connection.frameTimer)
        connection.frameTimer = undefined
      }
      if (connection.decoder.hasPending && !connection.frameTimer) {
        connection.frameTimer = setTimeout(() => {
          if (this.isCurrent(connection)) this.handleTransportFailure(new RequestError('FRAME_TIMEOUT', 'Incomplete frame timed out'))
        }, REQUEST_TIMEOUT_MS)
      }
    } catch (error) {
      if (this.isCurrent(connection)) this.handleTransportFailure(error)
    }
  }

  private queueFrame(connection: Transport, frame: Buffer, requestId: string): void {
    if (!this.isCurrent(connection) || !connection.secure) throw new RequestError('CONNECTION_CLOSED', 'TLS connection is not ready')
    connection.queue = connection.queue.filter(item => connection.broker.isPending(item.requestId))
    connection.queuedBytes = connection.queue.reduce((total, item) => total + item.frame.length, 0)
    if (connection.queuedBytes + connection.socket.writableLength + frame.length > MAX_SEND_QUEUE_BYTES) {
      this.handleTransportFailure(new RequestError('QUEUE_OVERFLOW', 'Connection send queue is full'))
      throw new RequestError('QUEUE_OVERFLOW', 'Connection send queue is full')
    }
    connection.queue.push({ frame, requestId })
    connection.queuedBytes += frame.length
    this.flush(connection)
  }

  private flush(connection: Transport): void {
    while (this.isCurrent(connection) && !connection.blocked && connection.queue.length > 0) {
      const item = connection.queue.shift()!
      connection.queuedBytes -= item.frame.length
      if (!connection.broker.markSent(item.requestId)) continue
      try {
        const writable = connection.socket.write(item.frame, error => {
          if (error && this.isCurrent(connection)) this.handleTransportFailure(new RequestError('CONNECTION_ERROR', 'Cannot write to TLS socket'))
        })
        connection.lastSent = performance.now()
        if (!writable) connection.blocked = true
        if (connection.ready && connection.heartbeatEnabled && !connection.heartbeatPending) this.armHeartbeat(connection)
      } catch (error) {
        this.handleTransportFailure(error)
      }
    }
  }

  private armHeartbeat(connection: Transport): void {
    clearTimeout(connection.heartbeatTimer)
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
        if (this.isCurrent(connection)) this.handleTransportFailure(error)
      })
    }, Math.max(0, HEARTBEAT_INTERVAL_MS - (performance.now() - connection.lastSent)))
  }
}
