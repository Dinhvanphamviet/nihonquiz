/**
 * @file protocol-codec.ts
 * @brief Mã hóa JSON, kiểm tra thông điệp và ghép/tách frame có tiền tố độ dài.
 */
import { TextDecoder } from 'node:util'
import { MAX_FRAME_BYTES, PROTOCOL_VERSION } from '../../shared/protocol'
import type { Action, EventMessage, EventName, RequestMessage, ResponseMessage } from '../../shared/protocol'
import { eventChecks, record, requestChecks, responseChecks } from './wire-validation'

export class ProtocolError extends Error {
  /**
   * @brief Tạo lỗi kiểm tra frame hoặc thông điệp giao thức.
   * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
   * @param code Mã lỗi cố định dùng phân loại ở tầng gọi.
   */
  constructor(message: string, readonly code = 'INVALID_ENVELOPE') {
    // Bước 1: Lưu thông báo và mã lỗi, mặc định INVALID_ENVELOPE.
    super(message)
    // Bước 2: Đặt tên ProtocolError để tầng transport chuẩn hóa lỗi.
    this.name = 'ProtocolError'
  }
}

const idPattern = /^[A-Za-z0-9_-]{1,64}$/
const actionPattern = /^[A-Z][A-Z0-9_]{0,63}$/
/**
 * @brief Kiểm tra trường thuộc trực tiếp đối tượng.
 * @param value Giá trị đầu vào cần kiểm tra.
 * @param key Tên thuộc tính cần kiểm tra trực tiếp trên đối tượng.
 * @return true nếu khóa là thuộc tính riêng của đối tượng.
 */
const owns = (value: object, key: PropertyKey): boolean => /* Bước 1: Kiểm tra trường thuộc trực tiếp đối tượng. */ Object.hasOwn(value, key)
/**
 * @brief Kiểm tra timestamp là số nguyên an toàn không âm.
 * @param v Giá trị chưa tin cậy cần kiểm tra.
 * @return true nếu giá trị phù hợp miền thời gian giao thức.
 */
const isTime = (v: unknown): boolean => /* Bước 1: Kiểm tra timestamp là số nguyên an toàn không âm. */ typeof v === 'number' && Number.isSafeInteger(v) && v >= 0

/**
 * @brief Giải mã UTF-8/JSON và kiểm tra các ràng buộc bổ sung trước khi dùng dữ liệu.
 * @param bytes Dữ liệu byte nhận được cần phân tích hoặc ghép.
 * @param consume Callback kiểm tra hoặc chuyển đổi đối tượng JSON đã phân tích.
 * @return Kết quả callback consume; ném lỗi nếu byte hoặc JSON không hợp lệ.
 */
function parseJson<T>(bytes: Uint8Array, consume: (value: unknown) => T): T {
  // Bước 1: Giới hạn độ dài, giải mã UTF-8 nghiêm ngặt và từ chối BOM.
  if (bytes.byteLength === 0 || bytes.byteLength > MAX_FRAME_BYTES) throw new ProtocolError('Invalid JSON byte length', 'PAYLOAD_TOO_LARGE')
  const text = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(bytes)
  if (text.charCodeAt(0) === 0xfeff) throw new ProtocolError('JSON must not contain a BOM')
  // Bước 2: Phân tích JSON và chuẩn bị ngăn xếp kiểm tra cấu trúc.
  const value: unknown = JSON.parse(text)
  const stack: Array<{ keys: Set<string> | null; expectsKey: boolean; container: object; key: string | number }> = []
  const realNumbers: Array<{ container: object; key: string | number; value: unknown }> = []
  const nonInteger = Symbol()
  // Bước 3: Quét token để phát hiện khóa trùng, NUL, surrogate lỗi và số không hữu hạn; đánh dấu số viết dạng thực.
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
        // Chặn NUL và cặp surrogate lỗi để chuỗi không bị cắt hoặc đổi nội dung khi chuyển sang UTF-8.
        if (code === 0) throw new ProtocolError('NUL is not allowed in JSON strings')
        if (code >= 0xd800 && code <= 0xdbff) {
          const low = token.charCodeAt(++j)
          if (!(low >= 0xdc00 && low <= 0xdfff)) throw new ProtocolError('Invalid Unicode surrogate')
        } else if (code >= 0xdc00 && code <= 0xdfff) throw new ProtocolError('Invalid Unicode surrogate')
      }
      const top = stack.at(-1)
      if (top?.keys && top.expectsKey) {
        // JSON.parse có thể chỉ giữ giá trị cuối. Từ chối khóa trùng để hai phía không hiểu khác nhau.
        if (top.keys.has(token)) throw new ProtocolError('Duplicate JSON key')
        top.keys.add(token)
        top.expectsKey = false
        top.key = token
      }
    } else if (c === '-' || (c >= '0' && c <= '9')) {
      const number = /^-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?/.exec(text.slice(i))![0]
      // Số JSON có số mũ quá lớn có thể thành Infinity trong JavaScript, nên từ chối trước khi dùng payload.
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
    // Bước 4: Chạy kiểm tra schema với dấu số thực, sau đó khôi phục các giá trị số trong finally.
    return consume(value)
  } finally {
    for (const number of realNumbers) Reflect.set(number.container, number.key, number.value)
  }
}

/**
 * @brief Chuẩn hóa lỗi codec để không lộ nội dung JSON đầu vào.
 * @param operation Thao tác hoặc ngữ cảnh được kiểm tra theo hợp đồng của hàm.
 * @return Kết quả operation; ném ProtocolError an toàn khi xử lý lỗi.
 */
function safely<T>(operation: () => T): T {
  // Bước 1: Chạy thao tác; giữ ProtocolError đã chuẩn hóa, đổi lỗi khác thành thông báo cố định.
  try { return operation() } catch (error) {
    // Giữ mã lỗi giao thức đã biết, nhưng không chuyển nguyên lỗi parser có thể chứa dữ liệu nhận được.
    if (error instanceof ProtocolError) throw error
    /* Không nhúng dữ liệu đầu vào hoặc lỗi JSON chứa credential vào message. */
    throw new ProtocolError('Invalid protocol message')
  }
}

/**
 * @brief Kiểm tra envelope và schema payload của request trước khi đóng frame.
 * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
 */
function validateRequest(message: unknown): void {
  // Bước 1: Kiểm tra version, type, ID, action cho phép và payload tương ứng; ném lỗi nếu sai.
  // Kiểm tra action thuộc bảng cho phép trước khi gọi bộ kiểm tra payload tương ứng.
  if (!record(message) || message.version !== PROTOCOL_VERSION || message.type !== 'request'
    || typeof message.request_id !== 'string' || !idPattern.test(message.request_id)
    || typeof message.action !== 'string' || !owns(requestChecks, message.action)
    || !record(message.payload) || !requestChecks[message.action as Action](message.payload)) {
    throw new ProtocolError('Invalid request fields', 'INVALID_PAYLOAD')
  }
}

/**
 * @brief Biểu diễn request thành JSON UTF-8 kèm tiền tố độ dài bốn byte.
 * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
 * @return Buffer gồm uint32 big-endian và nội dung JSON đã được kiểm tra.
 */
export function encodeFrame(message: RequestMessage): Buffer {
  // Bước 1: Chạy trong lớp chuẩn hóa lỗi để không lộ dữ liệu nhạy cảm.
  return safely(() => {
    // Bước 2: Kiểm tra request trước khi JSON.stringify và giới hạn số byte UTF-8.
    validateRequest(message)
    const json = JSON.stringify(message)
    if (typeof json !== 'string') throw new ProtocolError('Invalid request')
    const length = Buffer.byteLength(json, 'utf8')
    // Giới hạn theo độ dài UTF-8 vì số ký tự JavaScript có thể ít hơn số byte thực gửi.
    if (length === 0 || length > MAX_FRAME_BYTES) throw new ProtocolError('Request exceeds frame limit', 'PAYLOAD_TOO_LARGE')
    const payload = Buffer.from(json, 'utf8')
    // Bước 3: Kiểm tra lại dữ liệu sau stringify để phát hiện thay đổi do chuyển đổi JSON.
    return parseJson(payload, parsed => {
      validateRequest(parsed)
      // Bước 4: Cấp Buffer, ghi độ dài big-endian và sao chép JSON sau header.
      const frame = Buffer.allocUnsafe(length + 4)
      frame.writeUInt32BE(length, 0)
      payload.copy(frame, 4)
      return frame
    })
  })
}

/**
 * @brief Phân tích và kiểm tra response/event từ server.
 * @param bytes Dữ liệu byte nhận được cần phân tích hoặc ghép.
 * @return Response hoặc event hợp lệ; null với tên event chưa được hỗ trợ.
 */
export function parseServerMessage(bytes: Uint8Array): ResponseMessage | EventMessage | null {
  // Bước 1: Giải mã trong lớp chuẩn hóa lỗi và kiểm tra version, timestamp của envelope.
  return safely(() => parseJson(bytes, message => {
    if (!record(message) || message.version !== PROTOCOL_VERSION || !isTime(message.server_time)) throw new ProtocolError('Invalid server envelope')
    // Bước 2: Với response, kiểm tra ID/action/ok và payload thành công hoặc cấu trúc lỗi.
    if (message.type === 'response') {
      // Thiếu ID, action hoặc cờ kết quả thì broker không thể ghép phản hồi với yêu cầu đã gửi.
      if (typeof message.request_id !== 'string' || !idPattern.test(message.request_id)
        || typeof message.action !== 'string' || !actionPattern.test(message.action) || typeof message.ok !== 'boolean') {
        throw new ProtocolError('Invalid response envelope')
      }
      if (message.ok) {
        // Chỉ chuyển phản hồi thành công lên tầng gọi khi dữ liệu đúng schema của action và không kèm lỗi.
        if (owns(message, 'error') || !record(message.payload) || !owns(responseChecks, message.action)
          || !responseChecks[message.action as Action](message.payload)) throw new ProtocolError('Invalid success payload')
      } else {
        const error = message.error
        // Phản hồi lỗi không được kèm payload thành công. ANSWERS_CHANGED phải có revision để tải lại.
        if (owns(message, 'payload') || !record(error) || typeof error.code !== 'string' || error.code.length === 0
          || typeof error.message !== 'string' || !record(error.details)
          || (error.code === 'ANSWERS_CHANGED' && !isTime(error.details.answers_revision))) throw new ProtocolError('Invalid error response')
      }
      return message as ResponseMessage
    }
    // Bước 3: Với event, từ chối trường của response, kiểm tra schema; bỏ tên event chưa biết.
    if (message.type !== 'event' || typeof message.event !== 'string' || !actionPattern.test(message.event)
      || !record(message.payload) || ['request_id', 'action', 'ok'].some(key => owns(message, key))) throw new ProtocolError('Invalid event envelope')
    // Bỏ qua tên sự kiện mới để giữ tương thích. Sự kiện đã biết nhưng sai cấu trúc phải báo lỗi.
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

  /**
   * @brief Kiểm tra decoder đang giữ frame chưa hoàn chỉnh.
   * @return true nếu đã nhận ít nhất một byte header của frame hiện tại.
   */
  get hasPending(): boolean {
    // Bước 1: Dựa trên số byte header đang giữ để nhận biết frame dở.
    return this.headerUsed !== 0
  }

  /**
   * @brief Ghép dữ liệu luồng thành các frame hoàn chỉnh, giữ phần chưa đủ.
   * @param chunk Đoạn byte mới từ luồng nhận.
   * @param onFrame Callback nhận frame hoàn chỉnh; trả false để dừng lượt feed.
   * @return Mảng frame nếu không dùng callback; callback có thể trả false để dừng lượt đọc.
   */
  feed(chunk: Uint8Array, onFrame?: (frame: Buffer) => void | boolean): Buffer[] {
    // Bước 1: Chặn dùng lại decoder lỗi hoặc gọi feed lồng nhau; tạo view byte đầu vào.
    if (this.failed || this.feeding) throw new ProtocolError('Reset decoder before reuse or avoid recursive feed', 'INVALID_STATE')
    const frames: Buffer[] = []
    const bytes = Buffer.from(chunk.buffer, chunk.byteOffset, chunk.byteLength)
    let offset = 0
    // Bước 2: Đánh dấu đang đọc và bắt đầu xử lý dữ liệu trong try/finally.
    this.feeding = true
    try {
      while (offset < bytes.length) {
        // Bước 3: Ghép đủ header, đọc độ dài big-endian, kiểm tra giới hạn rồi cấp payload.
        if (this.headerUsed < 4) {
          const take = Math.min(4 - this.headerUsed, bytes.length - offset)
          bytes.copy(this.header, this.headerUsed, offset, offset + take)
          this.headerUsed += take
          offset += take
          if (this.headerUsed < 4) break
          const length = this.header.readUInt32BE(0)
          // Chặn độ dài sai trước khi cấp phát bộ đệm theo giá trị nhận từ mạng.
          if (length === 0 || length > MAX_FRAME_BYTES) throw new ProtocolError('Invalid frame length', length === 0 ? 'INVALID_PAYLOAD' : 'PAYLOAD_TOO_LARGE')
          this.payload = Buffer.allocUnsafe(length)
        }
        // Bước 4: Sao chép phần payload còn thiếu và cập nhật vị trí nhận.
        const take = Math.min(this.payload!.length - this.received, bytes.length - offset)
        bytes.copy(this.payload!, this.received, offset, offset + take)
        this.received += take
        offset += take
        // Bước 5: Khi đủ payload, reset frame hiện tại và phát callback hoặc thêm vào mảng kết quả.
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
      // Bước 6: Nếu lỗi thì reset và khóa decoder; luôn gỡ cờ feeding khi kết thúc.
      // Sau lỗi không còn chắc chắn về ranh giới frame. Bỏ dữ liệu dở và đánh dấu bộ giải mã đã lỗi.
      this.reset()
      this.failed = true
      throw error
    } finally {
      this.feeding = false
    }
  }

  /**
   * @brief Xử lý EOF và phát hiện kết nối kết thúc giữa frame.
   */
  finish(): void {
    // Bước 1: Ghi nhận có frame dở trước khi reset.
    const incomplete = this.hasPending
    this.reset()
    // Bước 2: Đánh dấu lỗi và ném ProtocolError nếu EOF đến khi chưa nhận đủ frame.
    // EOF giữa header hoặc payload là lỗi cắt frame, không phải kết thúc luồng bình thường.
    if (incomplete) { this.failed = true; throw new ProtocolError('EOF during frame') }
  }

  /**
   * @brief Xóa trạng thái frame để decoder có thể bắt đầu lại.
   */
  reset(): void {
    // Bước 1: Đưa bộ đếm header/payload về không.
    this.headerUsed = this.received = 0
    // Bước 2: Bỏ Buffer payload và xóa cờ failed.
    this.payload = null
    this.failed = false
  }
}
