import type {
  PageRequest, Page, User, SessionCredentials, SessionInfo, Topic, AvailableQuestionType,
  RoomSummary, Member, RoomResult, ExamConfig, ExamState, MyExamSummary, AnswerPage,
  SectionPage, AssetChunk, AssetMetadata, SavedAnswer, Result, Timestamp, PositiveInt,
  NonNegativeInt, BankFilter, BankGroupInput, BankUploadInput, BankType, BankGroupSummary,
  BankGroupDetail, BankWriteResult, BankAssetChunk, BankUploadState
} from './models'
import type { AppError } from './errors'

export const PROTOCOL_VERSION = 1 as const
export const MAX_FRAME_BYTES = 1048576
export const MAX_SEND_QUEUE_BYTES = 4194304
export const REQUEST_TIMEOUT_MS = 15000
export const HEARTBEAT_INTERVAL_MS = 20000
export const IDLE_TIMEOUT_MS = 60000
/* Mặc định để kiểm tra file ở client; server vẫn quyết định giới hạn thực tế. */
export const DEFAULT_BANK_MAX_FILE_BYTES = 104857600

/*
 * Cấu hình request khác cấu hình response đã chuẩn hóa:
 * thời lượng JLPT lấy từ danh mục server, client không gửi trường này.
 */
export type ExamConfigInput =
  | Extract<ExamConfig, { exam_format: 'custom' }>
  | (Omit<Extract<ExamConfig, { exam_format: 'jlpt' }>, 'duration_seconds'> & { duration_seconds?: never })
export type { PageRequest } from './models'
export interface ExamIdInput { exam_id: PositiveInt }
export interface RequestPayloads {
  HELLO: { client_name: string; client_version: string }
  PING: Record<string, never>
  REGISTER: { username: string; display_name: string; password: string }
  LOGIN: { username: string; password: string }
  RESUME_SESSION: { resume_token: string }
  LOGOUT: Record<string, never>
  GET_PROFILE: Record<string, never>
  UPDATE_PROFILE: { display_name: string }
  LIST_TOPICS: PageRequest
  LIST_QUESTION_TYPES: PageRequest & { jlpt_level: NonNullable<ExamConfig['jlpt_level']>; topic_id: PositiveInt | null }
  CREATE_ROOM: { config: ExamConfigInput }
  LIST_ROOMS: PageRequest & { status?: RoomSummary['status'] }
  JOIN_ROOM: { room_code: string }
  GET_ROOM: ExamIdInput
  LIST_ROOM_MEMBERS: ExamIdInput & PageRequest
  LEAVE_ROOM: ExamIdInput
  START_ROOM: ExamIdInput
  CLOSE_ROOM: ExamIdInput
  GET_ROOM_RESULTS: ExamIdInput & PageRequest
  START_PRACTICE: { config: ExamConfigInput }
  LIST_MY_EXAMS: PageRequest & { status?: ExamState['status'] }
  GET_EXAM: ExamIdInput
  GET_EXAM_ANSWERS: ExamIdInput & { answers_revision: NonNegativeInt; after_position?: NonNegativeInt; limit?: PositiveInt }
  GET_EXAM_SECTION: ExamIdInput & { section_position: PositiveInt; after_group_position?: NonNegativeInt; limit?: PositiveInt }
  GET_ASSET: ExamIdInput & { asset_id: string; offset: NonNegativeInt; length?: PositiveInt }
  UPDATE_ANSWER: ExamIdInput & SavedAnswer
  CLEAR_ANSWER: ExamIdInput & { position: PositiveInt }
  SUBMIT_EXAM: ExamIdInput
  GET_HISTORY: PageRequest & { mode?: Result['mode'] }
  BANK_LIST_TOPICS: PageRequest
  BANK_CREATE_TOPIC: { name: string }
  BANK_UPDATE_TOPIC: { topic_id: PositiveInt; name: string }
  BANK_GET_TYPE_CATALOG: Record<string, never>
  BANK_LIST_GROUPS: BankFilter
  BANK_GET_GROUP: { group_id: PositiveInt }
  BANK_CREATE_GROUP: { group: BankGroupInput }
  BANK_UPDATE_GROUP: { group_id: PositiveInt; group: BankGroupInput }
  BANK_SET_GROUP_ACTIVE: { group_id: PositiveInt; is_active: boolean }
  BANK_LIST_ASSETS: PageRequest
  BANK_GET_ASSET_CHUNK: { asset_id: string; offset: NonNegativeInt; length?: PositiveInt }
  BANK_UPLOAD_BEGIN: BankUploadInput
  BANK_UPLOAD_CHUNK: { upload_id: string; offset: NonNegativeInt; data_base64: string }
  BANK_UPLOAD_FINISH: { upload_id: string }
  BANK_UPLOAD_ABORT: { upload_id: string }
}
export type Action = keyof RequestPayloads
export type BankAction = Extract<Action, `BANK_${string}`>
export type RequestMessage<A extends Action = Action> = {
  [K in A]: { version: 1; type: 'request'; request_id: string; action: K; payload: RequestPayloads[K] }
}[A]
export type ResponseFor<A extends Action> = Extract<SuccessResponse, { action: A }> | ErrorResponse
export type EventName = keyof EventPayloads

export type EmptyPayload = Record<string, never> /* Chính xác {} cho lệnh không trả dữ liệu. */

/* Các kiểu dưới đây là payload, chưa bao gồm envelope response. */
export interface ResponsePayloads {
  HELLO: { protocol_version: 1; max_frame_bytes: 1048576;
    heartbeat_interval_seconds: 20; idle_timeout_seconds: 60 }
  PING: EmptyPayload
  REGISTER: { user: User }
  LOGIN: { user: User; session: SessionCredentials }
  RESUME_SESSION: { user: User; session: SessionInfo }
  LOGOUT: EmptyPayload
  GET_PROFILE: { user: User }
  UPDATE_PROFILE: { user: User }
  LIST_TOPICS: Page<Topic>
  LIST_QUESTION_TYPES: Page<AvailableQuestionType>
  CREATE_ROOM: { room: RoomSummary; config: ExamConfig }
  LIST_ROOMS: Page<RoomSummary>
  JOIN_ROOM: { room: RoomSummary }
  GET_ROOM: { room: RoomSummary; config: ExamConfig }
  LIST_ROOM_MEMBERS: Page<Member>
  LEAVE_ROOM: { exam_id: PositiveInt }
  START_ROOM: { exam: ExamState }
  CLOSE_ROOM: { exam_id: PositiveInt; closed_at: Timestamp }
  GET_ROOM_RESULTS: Page<RoomResult> & { exam_id: PositiveInt; question_count: PositiveInt }
  START_PRACTICE: { exam: ExamState }
  LIST_MY_EXAMS: Page<MyExamSummary>
  GET_EXAM: { exam: ExamState }
  GET_EXAM_ANSWERS: AnswerPage
  GET_EXAM_SECTION: SectionPage
  GET_ASSET: AssetChunk
  UPDATE_ANSWER: SavedAnswer & { exam_id: PositiveInt; answers_revision: NonNegativeInt }
  CLEAR_ANSWER: { exam_id: PositiveInt; position: PositiveInt;
    selected_option_position: null; answers_revision: NonNegativeInt }
  SUBMIT_EXAM: { result: Result }
  GET_HISTORY: Page<Result>
  BANK_LIST_TOPICS: Page<Topic>
  BANK_CREATE_TOPIC: { topic: Topic }
  BANK_UPDATE_TOPIC: { topic: Topic }
  BANK_GET_TYPE_CATALOG: { items: BankType[] }
  BANK_LIST_GROUPS: Page<BankGroupSummary>
  BANK_GET_GROUP: { group: BankGroupDetail }
  BANK_CREATE_GROUP: BankWriteResult
  BANK_UPDATE_GROUP: BankWriteResult
  BANK_SET_GROUP_ACTIVE: { group: BankGroupSummary }
  BANK_LIST_ASSETS: Page<AssetMetadata>
  BANK_GET_ASSET_CHUNK: BankAssetChunk
  BANK_UPLOAD_BEGIN: BankUploadState
  BANK_UPLOAD_CHUNK: BankUploadState
  BANK_UPLOAD_FINISH: { asset: AssetMetadata }
  BANK_UPLOAD_ABORT: EmptyPayload
}

/* Response thành công giữ action và kiểu payload tương ứng với nhau. */
export type SuccessResponse = {
  [A in keyof ResponsePayloads]: {
    version: 1
    type: 'response'
    request_id: string
    action: A
    ok: true
    server_time: Timestamp
    payload: ResponsePayloads[A]
  }
}[keyof ResponsePayloads]
export interface ErrorResponse {
  version: 1
  type: 'response'
  request_id: string
  action: string /* Giữ cả tên lệnh chưa biết khi trả UNKNOWN_ACTION. */
  ok: false
  server_time: Timestamp
  error: AppError
}
export type ResponseMessage = SuccessResponse | ErrorResponse

export interface EventPayloads {
  ROOM_LIST_UPDATED: EmptyPayload
  ROOM_UPDATED: { exam_id: PositiveInt }
  EXAM_STARTED: { exam_id: PositiveInt; started_at: Timestamp; deadline_at: Timestamp }
  SECTION_CHANGED: { exam_id: PositiveInt; section_position: PositiveInt;
    section_started_at: Timestamp; section_deadline_at: Timestamp }
  ATTEMPT_UPDATED: { exam_id: PositiveInt; answers_revision: NonNegativeInt }
  ATTEMPT_SUBMITTED: { result: Result }
  EXAM_CLOSED: { exam_id: PositiveInt; closed_at: Timestamp;
    reason: 'timeout' | 'room_closed' | 'practice_submitted' }
  SESSION_ENDED: { reason: 'expired' | 'revoked' | 'replaced' }
}
export type EventMessage = {
  [E in keyof EventPayloads]: {
    version: 1
    type: 'event'
    event: E
    server_time: Timestamp
    payload: EventPayloads[E]
  }
}[keyof EventPayloads]

