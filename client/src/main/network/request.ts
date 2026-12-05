import { performance } from 'node:perf_hooks'
import { randomUUID } from 'node:crypto'
import type { AppError } from '../../shared/errors'
import { PROTOCOL_VERSION, REQUEST_TIMEOUT_MS } from '../../shared/protocol'
import type { Action, RequestMessage, RequestPayloads, ResponseMessage, ResponsePayloads } from '../../shared/protocol'
import { encodeFrame, ProtocolError } from './codec'

export const MAX_TRACKED_REQUESTS = 256

export interface RequestMetadata { requestId: string; action: Action; generation: number }

export class RequestError extends Error {
  constructor(
    readonly code: string,
    message: string,
    readonly outcomeUnknown = false,
    readonly request?: Readonly<RequestMetadata>,
    readonly details: AppError['details'] = {},
  ) {
    super(message)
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

  constructor(
    readonly generation: number,
    private readonly write: (frame: Buffer, requestId: string) => void,
    private readonly now: () => number = () => performance.now(),
  ) {}

  sendRequest<A extends Action>(action: A, payload: RequestPayloads[A]): Promise<ResponsePayloads[A]> {
    if (!this.active) return Promise.reject(new RequestError('CONNECTION_CLOSED', 'Connection is closed'))
    this.expirePendingRequests(this.now())
    if (this.pending.size + this.uncertain.size >= MAX_TRACKED_REQUESTS) {
      return Promise.reject(new RequestError('REQUEST_LIMIT', 'Wait for outstanding responses or open a new connection'))
    }
    if (this.sequence === Number.MAX_SAFE_INTEGER) return Promise.reject(new RequestError('INVALID_STATE', 'Request IDs exhausted'))
    const requestId = `${this.prefix}_${(++this.sequence).toString(36)}`
    const metadata = { requestId, action, generation: this.generation }
    let frame: Buffer
    try {
      frame = encodeFrame({ version: PROTOCOL_VERSION, type: 'request', request_id: requestId, action, payload } as RequestMessage)
    } catch (error) {
      return Promise.reject(new RequestError(error instanceof ProtocolError ? error.code : 'INVALID_PAYLOAD', 'Invalid request data', false, metadata))
    }
    return new Promise<ResponsePayloads[A]>((resolve, reject) => {
      this.pending.set(requestId, {
        metadata, deadline: this.now() + REQUEST_TIMEOUT_MS, sent: false,
        resolve: value => resolve(value as ResponsePayloads[A]), reject,
      })
      this.scheduleExpiry()
      try { this.write(frame, requestId) } catch (error) {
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

  markSent(requestId: string): boolean {
    this.expirePendingRequests(this.now())
    const item = this.pending.get(requestId)
    if (!item) return false
    item.sent = true
    return true
  }

  isPending(requestId: string): boolean { return this.pending.has(requestId) }

  handleResponse(message: ResponseMessage): 'settled' | 'late' {
    this.expirePendingRequests(this.now())
    const item = this.pending.get(message.request_id)
    const metadata = item?.metadata ?? this.uncertain.get(message.request_id)
    if (!this.active || !metadata || metadata.action !== message.action || (item && !item.sent)) {
      throw new ProtocolError('Response does not match a sent request')
    }
    if (!item) {
      this.uncertain.delete(message.request_id)
      this.acknowledged.delete(message.request_id)
      return 'late'
    }
    this.pending.delete(message.request_id)
    this.scheduleExpiry()
    if (message.ok) item.resolve(message.payload)
    else item.reject(new RequestError(message.error.code, message.error.message, false, metadata, message.error.details))
    return 'settled'
  }

  expirePendingRequests(now: number): void {
    for (const [requestId, item] of this.pending) {
      if (item.deadline > now) continue
      this.pending.delete(requestId)
      if (item.sent) this.uncertain.set(requestId, item.metadata)
      item.reject(new RequestError('REQUEST_TIMEOUT', item.sent ? 'Request outcome is unknown' : 'Request expired before sending',
        item.sent, item.metadata))
    }
    this.scheduleExpiry()
  }

  getUncertainRequests(): Readonly<RequestMetadata>[] {
    return [...this.uncertain.values()].filter(item => !this.acknowledged.has(item.requestId)).map(item => ({ ...item }))
  }

  acknowledgeUncertainRequests(requests: readonly Readonly<RequestMetadata>[]): void {
    for (const request of requests) {
      if (request.generation === this.generation && this.uncertain.get(request.requestId)?.action === request.action) {
        this.acknowledged.add(request.requestId)
      }
    }
  }

  close(error: RequestError): Readonly<RequestMetadata>[] {
    this.active = false
    if (this.timer) clearTimeout(this.timer)
    this.timer = undefined
    for (const [requestId, item] of this.pending) {
      if (item.sent) this.uncertain.set(requestId, item.metadata)
      item.reject(new RequestError(error.code, error.message, item.sent, item.metadata))
    }
    const requests = this.getUncertainRequests()
    this.pending.clear()
    this.uncertain.clear()
    this.acknowledged.clear()
    return requests
  }

  private scheduleExpiry(): void {
    if (this.timer) clearTimeout(this.timer)
    this.timer = undefined
    if (!this.active || this.pending.size === 0) return
    let next = Infinity
    for (const item of this.pending.values()) next = Math.min(next, item.deadline)
    this.timer = setTimeout(() => this.expirePendingRequests(this.now()), Math.max(0, next - this.now()))
  }
}
