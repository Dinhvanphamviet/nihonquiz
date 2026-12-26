import type { AssetMetadata, User } from './models'
import type { RequestPayloads, ResponsePayloads } from './protocol'
import type { BankCall, BankUploadProgress, AuthState, ConnectionSettings, ConnectionStatus, IpcResult, PublicCall, PublicEventListener, Unsubscribe } from './ipc'

export interface AppInfo {
  name: string
  version: string
}

/* API do Preload cung cấp; IPC thô và Node.js được giữ riêng. */
export interface DesktopAPI extends BankDesktopAPI {
  cancelBankUpload(): Promise<IpcResult<Record<string, never>>>
  onBankUploadProgress(listener: (progress: BankUploadProgress) => void): Unsubscribe
  getRoomResults: PublicCall<'GET_ROOM_RESULTS'>
  startPractice(input: RequestPayloads['START_PRACTICE']): Promise<IpcResult<ResponsePayloads['START_PRACTICE'] & { server_time: number }>>
  getExam(input: RequestPayloads['GET_EXAM']): Promise<IpcResult<ResponsePayloads['GET_EXAM'] & { server_time: number }>>
  getExamAnswers: PublicCall<'GET_EXAM_ANSWERS'>
  getExamSection: {
    (input: RequestPayloads['GET_EXAM_SECTION'] & { review: true }): Promise<IpcResult<import('./models').HistorySectionPage>>
    (input: RequestPayloads['GET_EXAM_SECTION'] & { review?: false }): Promise<IpcResult<import('./models').SectionPage>>
  }
  updateAnswer: PublicCall<'UPDATE_ANSWER'>
  clearAnswer: PublicCall<'CLEAR_ANSWER'>
  submitExam: PublicCall<'SUBMIT_EXAM'>
  onSectionChanged(listener: PublicEventListener<'SECTION_CHANGED'>): Unsubscribe
  onAttemptUpdated(listener: PublicEventListener<'ATTEMPT_UPDATED'>): Unsubscribe
  onAttemptSubmitted(listener: PublicEventListener<'ATTEMPT_SUBMITTED'>): Unsubscribe
  downloadAsset(input: { exam_id: number; asset_id: string; byte_size: number; sha256: string; review?: boolean }): Promise<IpcResult<Uint8Array>>
  getAppInfo: () => Promise<AppInfo>
  connect(): Promise<IpcResult<ConnectionStatus>>
  disconnect(): Promise<IpcResult<ConnectionStatus>>
  getConnectionStatus(): Promise<ConnectionStatus>
  getConnectionSettings(): Promise<IpcResult<ConnectionSettings | null>>
  saveAndConnect(input: ConnectionSettings): Promise<IpcResult<ConnectionStatus>>
  onConnectionStatus(listener: (status: ConnectionStatus) => void): Unsubscribe
  getAuthState(): Promise<AuthState>
  onAuthState(listener: (state: AuthState) => void): Unsubscribe
  login(input: RequestPayloads['LOGIN']): Promise<IpcResult<User>>
  register(input: RequestPayloads['REGISTER']): Promise<IpcResult<User>>
  logout: PublicCall<'LOGOUT'>
  getProfile: PublicCall<'GET_PROFILE'>
  updateProfile: PublicCall<'UPDATE_PROFILE'>
  listTopics: PublicCall<'LIST_TOPICS'>
  listQuestionTypes: PublicCall<'LIST_QUESTION_TYPES'>
  createRoom: PublicCall<'CREATE_ROOM'>
  listRooms: PublicCall<'LIST_ROOMS'>
  joinRoom: PublicCall<'JOIN_ROOM'>
  getRoom: PublicCall<'GET_ROOM'>
  listRoomMembers: PublicCall<'LIST_ROOM_MEMBERS'>
  leaveRoom: PublicCall<'LEAVE_ROOM'>
  startRoom: PublicCall<'START_ROOM'>
  closeRoom: PublicCall<'CLOSE_ROOM'>
  listMyExams: PublicCall<'LIST_MY_EXAMS'>
  getHistory: PublicCall<'GET_HISTORY'>
  onRoomListUpdated(listener: PublicEventListener<'ROOM_LIST_UPDATED'>): Unsubscribe
  onRoomUpdated(listener: PublicEventListener<'ROOM_UPDATED'>): Unsubscribe
  onExamStarted(listener: PublicEventListener<'EXAM_STARTED'>): Unsubscribe
  onExamClosed(listener: PublicEventListener<'EXAM_CLOSED'>): Unsubscribe
}

/*
 * API nghiệp vụ định nghĩa ở T01 để triển khai tại các task sau; chưa được Preload cung cấp.
 * DesktopAPI chỉ khai báo phương thức đã thực thi. Không cung cấp token, IPC thô,
 * HELLO, PING hoặc RESUME_SESSION cho Renderer.
 */
export interface PlannedDesktopAPI extends DesktopAPI {
  /* Main xử lý SESSION_ENDED và phát AuthState/ConnectionStatus đã loại dữ liệu nhạy cảm. */
}

/* API admin T09.2.7 đã nối Main/Preload, không expose upload ID/chunk/path. */
export interface BankDesktopAPI {
  listBankTopics: BankCall<'BANK_LIST_TOPICS'>
  getBankTypeCatalog: BankCall<'BANK_GET_TYPE_CATALOG'>
  listBankQuestions: BankCall<'BANK_LIST_QUESTIONS'>
  getBankQuestion: BankCall<'BANK_GET_QUESTION'>
  createBankQuestion: BankCall<'BANK_CREATE_QUESTION'>
  updateBankQuestion: BankCall<'BANK_UPDATE_QUESTION'>
  setBankQuestionActive: BankCall<'BANK_SET_QUESTION_ACTIVE'>
  listBankAssets: BankCall<'BANK_LIST_ASSETS'>
  uploadBankAsset(input: { kind: 'image' | 'audio'; media_type: string; bytes: Uint8Array }): Promise<IpcResult<AssetMetadata>>
  previewBankAsset(input: { asset_id: string }): Promise<IpcResult<{ metadata: AssetMetadata; bytes: Uint8Array }>>
}

/** Alias giữ tương thích contract cũ; API ngân hàng đã có implementation. */
export interface PlannedBankDesktopAPI extends BankDesktopAPI {}
