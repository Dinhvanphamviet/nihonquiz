import { createHash } from 'node:crypto'
import { DEFAULT_BANK_MAX_FILE_BYTES } from '../../shared/protocol'
import type { AuthController } from '../auth/controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request'
import { record, requestChecks } from '../network/wireValidation'
import type { IpcResult } from '../../shared/ipc'
import type { EventPayloads, RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { ROOM_METHODS, ROOM_EVENTS, EXAM_METHODS, EXAM_EVENTS } from '../../shared/channels'

export type RoomAction = typeof ROOM_METHODS[keyof typeof ROOM_METHODS]
export type ExamAction = typeof EXAM_METHODS[keyof typeof EXAM_METHODS]
type RoomEvent = typeof ROOM_EVENTS[keyof typeof ROOM_EVENTS] | typeof EXAM_EVENTS[keyof typeof EXAM_EVENTS]
type RoomRequest = RoomAction | ExamAction | 'GET_ASSET'
const examWrites = new Set<RoomRequest>(['START_PRACTICE', 'UPDATE_ANSWER', 'CLEAR_ANSWER', 'SUBMIT_EXAM'])
const writes = new Set<RoomRequest>(['CREATE_ROOM', 'JOIN_ROOM', 'LEAVE_ROOM', 'START_ROOM', 'CLOSE_ROOM', 'START_PRACTICE', 'UPDATE_ANSWER', 'CLEAR_ANSWER', 'SUBMIT_EXAM'])
const messages: Record<string, string> = {
  ASSET_NOT_FOUND: 'Không tìm thấy tệp của đề thi.',
  EXAM_NOT_STARTED: 'Bài thi chưa bắt đầu.',
  EXAM_EXPIRED: 'Bài thi đã hết giờ.',
  EXAM_CLOSED: 'Bài thi đã đóng.',
  ATTEMPT_SUBMITTED: 'Bạn đã nộp bài.',
  SECTION_NOT_ACTIVE: 'Phần thi đã thay đổi. Vui lòng tải lại.',
  ANSWERS_CHANGED: 'Đáp án đã thay đổi. Vui lòng tải lại.',
  RESULTS_NOT_READY: 'Phòng chưa công bố kết quả.',
  QUESTION_NOT_FOUND: 'Không tìm thấy câu hỏi.',
  INVALID_OPTION: 'Lựa chọn không hợp lệ.',
  AUTH_REQUIRED: 'Vui lòng đăng nhập để tiếp tục.', INVALID_SESSION: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  CONNECTION_CLOSED: 'Kết nối đã thay đổi. Vui lòng chờ kết nối lại rồi tải lại phòng.',
  INVALID_PAYLOAD: 'Vui lòng kiểm tra lại cấu hình hoặc mã phòng.',
  FORBIDDEN: 'Bạn không có quyền mở hoặc thực hiện thao tác này trong phòng.',
  ROOM_NOT_FOUND: 'Không tìm thấy phòng thi. Vui lòng kiểm tra lại mã phòng.',
  ROOM_NOT_WAITING: 'Phòng đã bắt đầu hoặc kết thúc. Không thể tham gia, rời hoặc bắt đầu lại phòng.',
  ROOM_NOT_STARTED: 'Phòng chưa bắt đầu nên chưa thể kết thúc phòng.',
  EXAM_NOT_FOUND: 'Không tìm thấy bài thi.', INVALID_STATE: 'Phòng đã thay đổi trạng thái. Vui lòng tải lại.',
  INSUFFICIENT_QUESTIONS: 'Kho câu hỏi chưa đủ cho cấu hình này. Hãy giảm số lượng hoặc đổi bộ lọc.',
  PAYLOAD_TOO_LARGE: 'Cấu hình hoặc nội dung đề quá lớn. Hãy giảm số lượng câu hỏi.',
  SERVER_BUSY: 'Máy chủ đang bận. Vui lòng thử lại sau.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng tải lại.',
  REQUEST_LIMIT: 'Có quá nhiều yêu cầu. Vui lòng chờ một chút rồi thử lại.',
  INVALID_OPERATION: 'Đang xử lý thao tác phòng. Vui lòng chờ.',
  INTERNAL_ERROR: 'Không thể hoàn tất yêu cầu. Vui lòng thử lại.',
  OUTCOME_UNKNOWN: 'Chưa xác nhận được kết quả. Hãy kết nối lại và kiểm tra phòng trước khi thao tác lại.',
}

export class RoomsController {
  private epoch = 0
  private assetDownloads = 0
  private writePending = false
  private readonly unsubscribe: () => void
  constructor(private readonly network: TcpClient, private readonly auth: AuthController) {
    this.unsubscribe = auth.onAuthState(() => { ++this.epoch })
  }

  async call<A extends RoomRequest>(action: A, payload: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    const generation = this.network.connectionGeneration, epoch = this.epoch
    const fail = (code: string): IpcResult<never> => ({ ok: false, error: { code, message: messages[code], details: {} } })
    if (this.auth.getAuthState().status !== 'authenticated') return fail('AUTH_REQUIRED')
    if (this.network.state !== 'connected') return fail('CONNECTION_CLOSED')
    if (!requestChecks[action](payload)) return fail('INVALID_PAYLOAD')
    const writing = writes.has(action)
    if (writing && this.writePending) return fail('INVALID_OPERATION')
    if (writing) this.writePending = true
    try {
      const data = await this.network.sendRequest(action, payload)
      if (generation !== this.network.connectionGeneration || epoch !== this.epoch
        || this.auth.getAuthState().status !== 'authenticated') return fail(writing ? 'OUTCOME_UNKNOWN' : 'CONNECTION_CLOSED')
      return { ok: true, data }
    } catch (error) {
      if (epoch !== this.epoch || generation !== this.network.connectionGeneration)
        return fail(writing ? 'OUTCOME_UNKNOWN' : 'CONNECTION_CLOSED')
      if (examWrites.has(action) && error instanceof RequestError && error.outcomeUnknown) {
        // Close the old transport before reconciliation. Auth resumes on a fresh socket;
        // reads can then settle the outcome without sending the original write again.
        this.network.handleTransportFailure(new RequestError('REQUEST_TIMEOUT', 'Exam write outcome unknown'))
        return fail('OUTCOME_UNKNOWN')
      }
      this.auth.handleAuthenticatedRequestFailure(error, generation)
      const code = error instanceof RequestError && error.outcomeUnknown && writing ? 'OUTCOME_UNKNOWN'
        : error instanceof RequestError && Object.hasOwn(messages, error.code) ? error.code : 'INTERNAL_ERROR'
      return fail(code)
    } finally { if (writing) this.writePending = false }
  }

  async downloadAsset(input: unknown): Promise<IpcResult<Uint8Array>> {
    const fail = (code: string, message: string): IpcResult<never> => ({ ok: false, error: { code, message, details: {} } })
    if (!record(input)) return fail('INVALID_PAYLOAD', 'Dữ liệu tệp không hợp lệ.')
    const { exam_id, asset_id, byte_size, sha256, review } = input
    if (typeof exam_id !== 'number' || !Number.isSafeInteger(exam_id) || exam_id <= 0
      || typeof asset_id !== 'string' || !requestChecks.GET_ASSET({ exam_id, asset_id, offset: 0 })
      || (review !== undefined && typeof review !== "boolean")
      || typeof byte_size !== 'number' || !Number.isSafeInteger(byte_size) || byte_size <= 0
      || typeof sha256 !== 'string' || !/^[a-f0-9]{64}$/.test(sha256))
      return fail('INVALID_PAYLOAD', 'Dữ liệu tệp không hợp lệ.')
    if (byte_size > DEFAULT_BANK_MAX_FILE_BYTES) return fail('PAYLOAD_TOO_LARGE', 'Tệp của đề thi quá lớn.')
    if (this.assetDownloads >= 2) return fail('REQUEST_LIMIT', 'Đang tải tệp khác. Vui lòng thử lại.')
    const generation = this.network.connectionGeneration, epoch = this.epoch
    this.assetDownloads++
    try {
      const hash = createHash('sha256')
      let bytes: Uint8Array | undefined
      for (let offset = 0; offset < byte_size;) {
        if (generation !== this.network.connectionGeneration || epoch !== this.epoch)
          return fail('CONNECTION_CLOSED', messages.CONNECTION_CLOSED)
        const length = Math.min(49152, byte_size - offset)
        const result: IpcResult<ResponsePayloads['GET_ASSET']> = await this.call('GET_ASSET', { exam_id, asset_id, offset, length, ...(review === true ? { review } : {}) })
        if (!result.ok) return result
        const part: ResponsePayloads['GET_ASSET'] = result.data
        const chunk = Buffer.from(part.data_base64, 'base64')
        if (part.exam_id !== exam_id || part.asset_id !== asset_id || part.offset !== offset
          || part.byte_size !== byte_size || !chunk.length || chunk.length > length
          || chunk.toString('base64') !== part.data_base64 || part.eof !== (offset + chunk.length === byte_size))
          return fail('INTERNAL_ERROR', 'Dữ liệu tệp của đề thi không khớp.')
        bytes ??= new Uint8Array(byte_size)
        bytes.set(chunk, offset)
        hash.update(chunk)
        offset += chunk.length
      }
      if (!bytes || hash.digest('hex') !== sha256)
        return fail('INTERNAL_ERROR', 'Kiểm tra dữ liệu tệp của đề thi thất bại.')
      return { ok: true, data: bytes }
    } finally {
      this.assetDownloads--
    }
  }

  async callTimed<A extends 'GET_EXAM' | 'START_PRACTICE'>(action: A, payload: RequestPayloads[A]):
    Promise<IpcResult<ResponsePayloads[A] & { server_time: number }>> {
    const result = await this.call(action, payload)
    if (!result.ok) return result
    const server_time = this.network.serverTime
    if (server_time === null) return { ok: false, error: { code: 'CONNECTION_CLOSED',
      message: messages.CONNECTION_CLOSED, details: {} } }
    return { ok: true, data: { ...result.data, server_time } }
  }

  onEvent<E extends RoomEvent>(name: E, listener: (payload: EventPayloads[E]) => void): () => void {
    return this.network.subscribeEvent(name, payload => {
      if (this.network.state === 'connected' && this.auth.getAuthState().status === 'authenticated') listener(payload)
    })
  }

  dispose(): void { ++this.epoch; this.unsubscribe() }
}
