import { TextDecoder } from 'node:util'
import { MAX_FRAME_BYTES, PROTOCOL_VERSION } from '../../shared/protocol'
import type { Action, EventMessage, EventName, RequestMessage, ResponseMessage } from '../../shared/protocol'
import { eventChecks, record, requestChecks, responseChecks } from './wireValidation'

export class ProtocolError extends Error {
  constructor(message: string, readonly code = 'INVALID_ENVELOPE') {
    super(message)
    this.name = 'ProtocolError'
  }
}

const idPattern = /^[A-Za-z0-9_-]{1,64}$/
const actionPattern = /^[A-Z][A-Z0-9_]{0,63}$/
const owns = (value: object, key: PropertyKey): boolean => Object.hasOwn(value, key)
const isTime = (v: unknown): boolean => typeof v === 'number' && Number.isSafeInteger(v) && v >= 0

function parseJson<T>(bytes: Uint8Array, consume: (value: unknown) => T): T {
  if (bytes.byteLength === 0 || bytes.byteLength > MAX_FRAME_BYTES) throw new ProtocolError('Invalid JSON byte length', 'PAYLOAD_TOO_LARGE')
  const text = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(bytes)
  if (text.charCodeAt(0) === 0xfeff) throw new ProtocolError('JSON must not contain a BOM')
  const value: unknown = JSON.parse(text)
  const stack: Array<{ keys: Set<string> | null; expectsKey: boolean; container: object; key: string | number }> = []
  const realNumbers: Array<{ container: object; key: string | number; value: unknown }> = []
  const nonInteger = Symbol()
  for (let i = 0; i < text.length; i++) {
    const c = text[i]
    if (c === '{' || c === '[') {
      const parent = stack.at(-1)
      const container = parent ? Reflect.get(parent.container, parent.key) : value
      stack.push({ keys: c === '{' ? new Set() : null, expectsKey: c === '{', container: container as object, key: c === '[' ? 0 : '' })
    }
    else if (c === '}' || c === ']') stack.pop()
    else if (c === ',') {
      const top = stack.at(-1)!
      if (top.keys) top.expectsKey = true
      else top.key = (top.key as number) + 1
    }
    else if (c === '"') {
      const start = i++
      while (i < text.length && text[i] !== '"') { if (text[i] === '\\') i++; i++ }
      const token: string = JSON.parse(text.slice(start, i + 1))
      for (let j = 0; j < token.length; j++) {
        const code = token.charCodeAt(j)
        if (code === 0) throw new ProtocolError('NUL is not allowed in JSON strings')
        if (code >= 0xd800 && code <= 0xdbff) {
          const low = token.charCodeAt(++j)
          if (!(low >= 0xdc00 && low <= 0xdfff)) throw new ProtocolError('Invalid Unicode surrogate')
        } else if (code >= 0xdc00 && code <= 0xdfff) throw new ProtocolError('Invalid Unicode surrogate')
      }
      const top = stack.at(-1)
      if (top?.keys && top.expectsKey) {
        if (top.keys.has(token)) throw new ProtocolError('Duplicate JSON key')
        top.keys.add(token)
        top.expectsKey = false
        top.key = token
      }
    } else if (c === '-' || (c >= '0' && c <= '9')) {
      const number = /^-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?/.exec(text.slice(i))![0]
      if (!Number.isFinite(Number(number))) throw new ProtocolError('Non-finite JSON number')
      const parent = stack.at(-1)
      if (parent && /[.eE]/.test(number)) {
        realNumbers.push({ container: parent.container, key: parent.key, value: Reflect.get(parent.container, parent.key) })
        Reflect.set(parent.container, parent.key, nonInteger)
      }
      i += number.length - 1
    }
  }
  try {
    return consume(value)
  } finally {
    for (const number of realNumbers) Reflect.set(number.container, number.key, number.value)
  }
}

function safely<T>(operation: () => T): T {
  try { return operation() } catch (error) {
    if (error instanceof ProtocolError) throw error
    /* Không nhúng dữ liệu đầu vào hoặc lỗi JSON chứa credential vào message. */
    throw new ProtocolError('Invalid protocol message')
  }
}

function validateRequest(message: unknown): void {
  if (!record(message) || message.version !== PROTOCOL_VERSION || message.type !== 'request'
    || typeof message.request_id !== 'string' || !idPattern.test(message.request_id)
    || typeof message.action !== 'string' || !owns(requestChecks, message.action)
    || !record(message.payload) || !requestChecks[message.action as Action](message.payload)) {
    throw new ProtocolError('Invalid request fields', 'INVALID_PAYLOAD')
  }
}

export function encodeFrame(message: RequestMessage): Buffer {
  return safely(() => {
    validateRequest(message)
    const json = JSON.stringify(message)
    if (typeof json !== 'string') throw new ProtocolError('Invalid request')
    const length = Buffer.byteLength(json, 'utf8')
    if (length === 0 || length > MAX_FRAME_BYTES) throw new ProtocolError('Request exceeds frame limit', 'PAYLOAD_TOO_LARGE')
    const payload = Buffer.from(json, 'utf8')
    return parseJson(payload, parsed => {
      validateRequest(parsed)
      const frame = Buffer.allocUnsafe(length + 4)
      frame.writeUInt32BE(length, 0)
      payload.copy(frame, 4)
      return frame
    })
  })
}

export function parseServerMessage(bytes: Uint8Array): ResponseMessage | EventMessage | null {
  return safely(() => parseJson(bytes, message => {
    if (!record(message) || message.version !== PROTOCOL_VERSION || !isTime(message.server_time)) throw new ProtocolError('Invalid server envelope')
    if (message.type === 'response') {
      if (typeof message.request_id !== 'string' || !idPattern.test(message.request_id)
        || typeof message.action !== 'string' || !actionPattern.test(message.action) || typeof message.ok !== 'boolean') {
        throw new ProtocolError('Invalid response envelope')
      }
      if (message.ok) {
        if (owns(message, 'error') || !record(message.payload) || !owns(responseChecks, message.action)
          || !responseChecks[message.action as Action](message.payload)) throw new ProtocolError('Invalid success payload')
      } else {
        const error = message.error
        if (owns(message, 'payload') || !record(error) || typeof error.code !== 'string' || error.code.length === 0
          || typeof error.message !== 'string' || !record(error.details)
          || (error.code === 'ANSWERS_CHANGED' && !isTime(error.details.answers_revision))) throw new ProtocolError('Invalid error response')
      }
      return message as ResponseMessage
    }
    if (message.type !== 'event' || typeof message.event !== 'string' || !actionPattern.test(message.event)
      || !record(message.payload) || ['request_id', 'action', 'ok'].some(key => owns(message, key))) throw new ProtocolError('Invalid event envelope')
    if (!owns(eventChecks, message.event)) return null
    if (!eventChecks[message.event as EventName](message.payload)) throw new ProtocolError('Invalid event payload')
    return message as EventMessage
  }))
}

export class FrameDecoder {
  private header = Buffer.alloc(4)
  private headerUsed = 0
  private payload: Buffer | null = null
  private received = 0
  private failed = false
  private feeding = false

  get hasPending(): boolean { return this.headerUsed !== 0 }

  feed(chunk: Uint8Array, onFrame?: (frame: Buffer) => void | boolean): Buffer[] {
    if (this.failed || this.feeding) throw new ProtocolError('Reset decoder before reuse or avoid recursive feed', 'INVALID_STATE')
    const frames: Buffer[] = []
    const bytes = Buffer.from(chunk.buffer, chunk.byteOffset, chunk.byteLength)
    let offset = 0
    this.feeding = true
    try {
      while (offset < bytes.length) {
        if (this.headerUsed < 4) {
          const take = Math.min(4 - this.headerUsed, bytes.length - offset)
          bytes.copy(this.header, this.headerUsed, offset, offset + take)
          this.headerUsed += take
          offset += take
          if (this.headerUsed < 4) break
          const length = this.header.readUInt32BE(0)
          if (length === 0 || length > MAX_FRAME_BYTES) throw new ProtocolError('Invalid frame length', length === 0 ? 'INVALID_PAYLOAD' : 'PAYLOAD_TOO_LARGE')
          this.payload = Buffer.allocUnsafe(length)
        }
        const take = Math.min(this.payload!.length - this.received, bytes.length - offset)
        bytes.copy(this.payload!, this.received, offset, offset + take)
        this.received += take
        offset += take
        if (this.received === this.payload!.length) {
          const frame = this.payload!
          this.headerUsed = this.received = 0
          this.payload = null
          if (onFrame) {
            if (onFrame(frame) === false) return frames
          } else frames.push(frame)
        }
      }
      return frames
    } catch (error) {
      this.reset()
      this.failed = true
      throw error
    } finally {
      this.feeding = false
    }
  }

  finish(): void {
    const incomplete = this.hasPending
    this.reset()
    if (incomplete) { this.failed = true; throw new ProtocolError('EOF during frame') }
  }

  reset(): void {
    this.headerUsed = this.received = 0
    this.payload = null
    this.failed = false
  }
}
