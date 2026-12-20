import type { AuthController } from '../auth/controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request'
import { requestChecks } from '../network/wireValidation'
import type { IpcResult } from '../../shared/ipc'
import type { EventPayloads, RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { ROOM_METHODS, ROOM_EVENTS } from '../../shared/channels'

export type RoomAction = typeof ROOM_METHODS[keyof typeof ROOM_METHODS]
type RoomEvent = typeof ROOM_EVENTS[keyof typeof ROOM_EVENTS]
const writes = new Set<RoomAction>(['CREATE_ROOM', 'JOIN_ROOM', 'LEAVE_ROOM', 'START_ROOM', 'CLOSE_ROOM'])
const messages: Record<string, string> = {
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
  private writePending = false
  private readonly unsubscribe: () => void
  constructor(private readonly network: TcpClient, private readonly auth: AuthController) {
    this.unsubscribe = auth.onAuthState(() => { ++this.epoch })
  }

  async call<A extends RoomAction>(action: A, payload: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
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
      this.auth.handleAuthenticatedRequestFailure(error, generation)
      const code = error instanceof RequestError && error.outcomeUnknown && writing ? 'OUTCOME_UNKNOWN'
        : error instanceof RequestError && Object.hasOwn(messages, error.code) ? error.code : 'INTERNAL_ERROR'
      return fail(code)
    } finally { if (writing) this.writePending = false }
  }

  onEvent<E extends RoomEvent>(name: E, listener: (payload: EventPayloads[E]) => void): () => void {
    return this.network.subscribeEvent(name, payload => {
      if (this.network.state === 'connected' && this.auth.getAuthState().status === 'authenticated') listener(payload)
    })
  }

  dispose(): void { ++this.epoch; this.unsubscribe() }
}
