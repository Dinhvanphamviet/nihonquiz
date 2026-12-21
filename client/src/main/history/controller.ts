import type { AuthController } from '../auth/controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request'
import { requestChecks } from '../network/wireValidation'
import type { IpcResult } from '../../shared/ipc'
import type { RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { HISTORY_METHODS } from '../../shared/channels'

export type HistoryAction = typeof HISTORY_METHODS[keyof typeof HISTORY_METHODS]
const messages: Record<string, string> = {
  AUTH_REQUIRED: 'Vui lòng đăng nhập để xem các lượt thi và lịch sử của bạn.',
  INVALID_SESSION: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  CONNECTION_CLOSED: 'Kết nối đã thay đổi. Vui lòng kết nối lại rồi tải lại dữ liệu.',
  INVALID_PAYLOAD: 'Vui lòng kiểm tra lại bộ lọc và phân trang.',
  FORBIDDEN: 'Bạn không có quyền đọc dữ liệu này.',
  SERVER_BUSY: 'Máy chủ đang bận. Vui lòng thử lại sau.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng tải lại dữ liệu.',
  REQUEST_LIMIT: 'Có quá nhiều yêu cầu. Vui lòng chờ một chút rồi thử lại.',
  PAYLOAD_TOO_LARGE: 'Trang dữ liệu quá lớn. Vui lòng giảm số mục mỗi trang.',
  INTERNAL_ERROR: 'Chưa thể tải dữ liệu lượt thi hoặc lịch sử. Vui lòng thử lại.',
}

export class HistoryController {
  private epoch = 0
  private disposed = false
  private readonly unsubscribe: () => void
  constructor(private readonly network: TcpClient, private readonly auth: AuthController) {
    this.unsubscribe = auth.onAuthState(() => { ++this.epoch })
  }
  async call<A extends HistoryAction>(action: A, input: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    const generation = this.network.connectionGeneration, epoch = this.epoch
    const current = () => !this.disposed && epoch === this.epoch && generation === this.network.connectionGeneration
      && this.auth.getAuthState().status === 'authenticated'
    const fail = (code: string): IpcResult<never> => ({ ok: false, error: { code, message: messages[code], details: {} } })
    if (this.disposed || this.network.state !== 'connected') return fail('CONNECTION_CLOSED')
    if (this.auth.getAuthState().status !== 'authenticated') return fail('AUTH_REQUIRED')
    if (!requestChecks[action](input)) return fail('INVALID_PAYLOAD')
    try {
      const data = await this.network.sendRequest(action, input)
      return current() ? { ok: true, data } : fail('CONNECTION_CLOSED')
    } catch (error) {
      if (!current()) return fail('CONNECTION_CLOSED')
      this.auth.handleAuthenticatedRequestFailure(error, generation)
      const code = error instanceof RequestError && Object.hasOwn(messages, error.code) ? error.code : 'INTERNAL_ERROR'
      return fail(code)
    }
  }
  dispose(): void { this.disposed = true; ++this.epoch; this.unsubscribe() }
}
