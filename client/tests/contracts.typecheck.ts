import type { PlannedDesktopAPI, PlannedBankDesktopAPI } from '../src/shared/desktop'
import type { QuestionOption, BankQuestionInput, BankType } from '../src/shared/models'
import type { Action, ExamConfigInput, RequestMessage, ResponsePayloads, BankAction, ResponseMessage, ResponseFor } from '../src/shared/protocol'
import type { PublicCall } from '../src/shared/ipc'
import type { DesktopAPI } from '../src/shared/desktop'
import type { IPC_CHANNELS } from '../src/shared/channels'

type Assert<T extends true> = T
type Equal<A, B> = [A] extends [B] ? [B] extends [A] ? true : false : false
export type EveryActionHasResponse = Assert<Equal<Action, keyof ResponsePayloads>>
export type EveryBankActionHasResponse = Assert<Equal<BankAction, Extract<keyof ResponsePayloads, `BANK_${string}`>>>
type PlannedMethods = Exclude<keyof PlannedDesktopAPI | keyof PlannedBankDesktopAPI, `on${string}`>
export type EveryPlannedMethodHasChannel = Assert<PlannedMethods extends keyof typeof IPC_CHANNELS ? true : false>

const bankRequest: RequestMessage = { version: 1, type: 'request', request_id: 'bank_1', action: 'BANK_SET_QUESTION_ACTIVE', payload: { question_id: 1, is_active: false } }
// @ts-expect-error Payload admin phải khớp action.
const wrongBankPayload: RequestMessage = { version: 1, type: 'request', request_id: 'bank_2', action: 'BANK_LIST_TOPICS', payload: { group_id: 1 } }
const bankResponse: ResponseMessage = { version: 1, type: 'response', request_id: 'bank_2', action: 'BANK_LIST_TOPICS', ok: true, server_time: 0, payload: { items: [{ id: 1, name: 'Từ vựng' }], limit: 20, offset: 0, has_more: false } }
const bankResponseFor: ResponseFor<'BANK_LIST_TOPICS'> = bankResponse
// @ts-expect-error Response admin giữ đúng payload theo action trong envelope chung.
const wrongBankResponse: ResponseMessage = { version: 1, type: 'response', request_id: 'bank_2', action: 'BANK_LIST_TOPICS', ok: true, server_time: 0, payload: { group_id: 1 } }
// @ts-expect-error Main quản lý upload chunk, không expose lời gọi này trực tiếp cho Renderer.
export type HiddenUploadCall = PublicCall<'BANK_UPLOAD_CHUNK'>
// @ts-expect-error Cấp và dạng câu hỏi phải cùng null hoặc cùng có giá trị.
const wrongBankLevel: BankQuestionInput = { position: 1, topic_id: 1, difficulty: 1, prompt: { blocks: [] }, target_ref_id: null, correct_option_position: 1, is_active: true, options: [], jlpt_level: null, question_type: 'reading_short' }
void bankRequest; void wrongBankPayload; void wrongBankLevel
void bankResponseFor; void wrongBankResponse
async function bankRendererContract(api: PlannedBankDesktopAPI): Promise<void> {
  await api.getBankTypeCatalog()
  await api.listBankQuestions({ question_difficulty: 2, jlpt_level: null })
  // @ts-expect-error Bộ lọc độ khó nhóm đã bỏ.
  await api.listBankQuestions({ group_difficulty: null })
  // @ts-expect-error Loại nhóm/đơn đã bỏ vì kho chỉ còn câu đơn.
  await api.listBankQuestions({ entry_kind: 'single' })
  // @ts-expect-error Không còn chế độ lọc nhóm.
  await api.listBankQuestions({ entry_kind: 'group', limit: 12, offset: 12 })
  // @ts-expect-error Omit means all; all is not a wire value.
  await api.listBankQuestions({ entry_kind: 'all' })
  // @ts-expect-error entry_kind is optional but not nullable.
  await api.listBankQuestions({ entry_kind: null })
  // @ts-expect-error Preview admin không nhận exam_id hoặc đường dẫn server.
  await api.previewBankAsset({ exam_id: 1, storage_key: '/private/path' })
  // @ts-expect-error Renderer không điều khiển upload_id hoặc gửi action tùy ý.
  await api.bankUploadChunk({ upload_id: 'secret' })
}
void bankRendererContract

const request: RequestMessage = {
  version: 1, type: 'request', request_id: 'request_1', action: 'GET_EXAM_ANSWERS',
  payload: { exam_id: 1, answers_revision: 0, limit: 100 }
}
void request
async function authContract(api: DesktopAPI): Promise<void> {
  const result = await api.login({ username: 'viet', password: 'password123' })
  if (result.ok) {
    const displayName: string = result.data.display_name
    // @ts-expect-error Renderer chỉ nhận User, không nhận token đăng nhập.
    result.data.session.resume_token
    void displayName
  }
  await api.getAuthState()
  await api.getConnectionSettings()
  await api.saveAndConnect({ host: '192.168.1.10', port: 8443 })
  // @ts-expect-error Renderer không được gửi thiết lập TLS hoặc đường dẫn tệp qua API endpoint.
  await api.saveAndConnect({ host: '192.168.1.10', port: 8443, rejectUnauthorized: false })
  // @ts-expect-error Main tự gửi token, không expose RESUME_SESSION.
  api.resumeSession('token')
}
void authContract
// @ts-expect-error Bắt buộc có revision; payload phải khớp action.
const missingRevision: RequestMessage = { version: 1, type: 'request', request_id: '1', action: 'GET_EXAM_ANSWERS', payload: { exam_id: 1 } }
// @ts-expect-error Lựa chọn number_only bắt buộc có content=null.
const invalidOption: QuestionOption = { position: 1, presentation: 'number_only', content: { blocks: [] } }
// @ts-expect-error Request JLPT không được đặt thời lượng.
const jlptWithDuration: ExamConfigInput = { exam_format: 'jlpt', selection_mode: 'total', jlpt_level: 'N5', topic_id: null, duration_seconds: 60, difficulty_quotas: { '1': 1, '2': 0, '3': 0, '4': 0, '5': 0 } }
void missingRevision; void invalidOption; void jlptWithDuration

/* Chỉ kiểm tra lúc biên dịch; không chạy hàm này hoặc nối API dự kiến vào Preload. */
async function rendererContract(api: PlannedDesktopAPI): Promise<void> {
  const result = await api.login({ username: 'viet', password: 'example' })
  if (result.ok) {
    const role: 'user' | 'admin' = result.data.role
    void role
    // @ts-expect-error Renderer chỉ nhận User, không nhận thông tin token phiên.
    result.data.session.resume_token
  }
  await api.getProfile()
  await api.getExamAnswers({ exam_id: 1, answers_revision: 2 })
  // @ts-expect-error Renderer không có cầu nối gửi action tùy ý.
  api.sendRequest('LOGIN', {})
  // @ts-expect-error Electron Main tự quản lý khôi phục phiên.
  api.resumeSession({ resume_token: 'secret' })
  // @ts-expect-error Đăng ký không được tự cấp quyền admin.
  api.register({ username: 'viet', password: 'example', display_name: 'Viet', role: 'admin' })
  // @ts-expect-error Payload không khớp phương thức được gọi.
  api.getExamAnswers({ room_code: 'ABC123' })
}
void rendererContract

const bankCatalogType: BankType = {code:'reading_short',category:'reading',position:1,option_count:4,levels:['N5']}
// @ts-expect-error Catalog kho không còn đơn vị chọn dành cho ghép đề.
const oldBankCatalogType: BankType = {...bankCatalogType,selection_unit:'group'}
void bankCatalogType; void oldBankCatalogType
