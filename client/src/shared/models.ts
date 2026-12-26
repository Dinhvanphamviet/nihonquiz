/* DTO truyền trên mạng theo mục 5 của docs/protocol.md; vẫn phải kiểm tra lúc chạy. */
/* Tất cả số nguyên không vượt Number.MAX_SAFE_INTEGER = 9007199254740991. */
export type NonNegativeInt = number /* Số nguyên >= 0. */
export type PositiveInt = number /* Số nguyên >= 1. */
export type Timestamp = NonNegativeInt /* Unix UTC theo giây. */
export type Difficulty = 1 | 2 | 3 | 4 | 5
export type JlptLevel = 'N1' | 'N2' | 'N3' | 'N4' | 'N5'
export type ExamMode = 'room' | 'practice'
export type ExamStatus = 'waiting' | 'running' | 'finished'
export type SubmitReason = 'manual' | 'timeout' | 'room_closed'
export type UserRole = 'user' | 'admin'
export type Category = 'vocabulary' | 'grammar' | 'reading' | 'listening'
export type SectionCode = 'custom' | 'knowledge_reading' | 'vocabulary'
  | 'grammar_reading' | 'listening'
export type QuestionTypeCode = 'kanji_reading' | 'orthography' | 'word_formation'
  | 'contextual_expression' | 'paraphrase' | 'usage' | 'grammar_form'
  | 'sentence_composition' | 'text_grammar' | 'reading_short' | 'reading_medium'
  | 'reading_long' | 'reading_integrated' | 'reading_thematic'
  | 'reading_information' | 'listening_task' | 'listening_points'
  | 'listening_outline' | 'listening_utterance' | 'listening_quick'
  | 'listening_integrated'

export interface User {
  id: PositiveInt
  username: string
  display_name: string
  role: UserRole
}
export interface SessionInfo { expires_at: Timestamp }
export interface SessionCredentials extends SessionInfo { resume_token: string }
export interface Topic { id: PositiveInt; name: string }
export interface AvailableQuestionType {
  question_type: QuestionTypeCode
  category: Category
  selection_unit: 'question' | 'group'
  available_count: PositiveInt
  level_1_count: NonNegativeInt
  level_2_count: NonNegativeInt
  level_3_count: NonNegativeInt
  level_4_count: NonNegativeInt
  level_5_count: NonNegativeInt
  unrated_count: NonNegativeInt
}
export interface PageRequest { limit?: PositiveInt; offset?: NonNegativeInt }
export interface Page<T> {
  items: T[]
  limit: PositiveInt /* 1..100; giá trị limit đã chấp nhận trong request. */
  offset: NonNegativeInt
  has_more: boolean
}
export interface RoomSummary {
  exam_id: PositiveInt
  room_code: string /* Không null vì đây luôn là phòng, không phải practice. */
  owner_id: PositiveInt
  owner_name: string
  status: ExamStatus
  member_count: PositiveInt /* Bao gồm chủ phòng. */
  question_count: PositiveInt | null
  duration_seconds: PositiveInt
  deadline_at: Timestamp | null
  exam_format: 'custom' | 'jlpt'
  jlpt_level: JlptLevel | null
  selection_mode: 'total' | 'by_type'
}
export interface Member {
  user_id: PositiveInt
  display_name: string
  is_owner: boolean
  joined_at: Timestamp
  submitted_at: Timestamp | null
}
export interface Result {
  exam_id: PositiveInt
  user_id: PositiveInt
  mode: ExamMode
  room_code: string | null /* Null khi mode = practice. */
  started_at: Timestamp
  submitted_at: Timestamp
  submit_reason: SubmitReason
  correct_count: NonNegativeInt
  question_count: PositiveInt
}
export interface RoomResult extends Result {
  mode: 'room'
  room_code: string
  display_name: string
}

export interface DifficultyQuotas {
  '1': NonNegativeInt
  '2': NonNegativeInt
  '3': NonNegativeInt
  '4': NonNegativeInt
  '5': NonNegativeInt
}
export interface TypeQuota {
  question_type: QuestionTypeCode
  difficulty: Difficulty | null
  quantity: PositiveInt
}
/* Cấu hình trong RESPONSE đã chuẩn hóa, khác request JLPT bỏ duration_seconds. */
export interface ConfigBase { topic_id: PositiveInt | null; duration_seconds: PositiveInt }
export type ExamConfig = ConfigBase & (
  | { exam_format: 'custom'; selection_mode: 'total'; jlpt_level: JlptLevel | null;
      difficulty_quotas: DifficultyQuotas }
  | { exam_format: 'jlpt'; selection_mode: 'total'; jlpt_level: JlptLevel;
      difficulty_quotas: DifficultyQuotas }
  | { exam_format: 'custom'; selection_mode: 'by_type'; jlpt_level: JlptLevel;
      type_quotas: TypeQuota[] }
)
export interface Section {
  position: PositiveInt
  section_code: SectionCode
  duration_seconds: PositiveInt
  start_offset_seconds: NonNegativeInt
}
export interface AttemptState {
  joined_at: Timestamp
  submitted_at: Timestamp | null
  submit_reason: SubmitReason | null
  answer_count: NonNegativeInt
  answers_revision: NonNegativeInt
}
export interface ExamState {
  exam_id: PositiveInt
  mode: ExamMode
  status: ExamStatus /* Trạng thái toàn đề, không phải trạng thái nộp cá nhân. */
  config: ExamConfig
  question_count: PositiveInt | null
  created_at: Timestamp
  started_at: Timestamp | null
  deadline_at: Timestamp | null
  closed_at: Timestamp | null
  sections: Section[]
  current_section_position: PositiveInt | null
  attempt: AttemptState /* Luôn có: chỉ người có bài làm được GET_EXAM. */
  result: Result | null
}
export interface MyExamSummary {
  exam_id: PositiveInt
  mode: ExamMode
  room_code: string | null
  status: ExamStatus
  started_at: Timestamp | null
  deadline_at: Timestamp | null
  submitted_at: Timestamp | null
}
export interface SavedAnswer {
  position: PositiveInt
  selected_option_position: PositiveInt
}
export interface AnswerPage {
  exam_id: PositiveInt
  answers_revision: NonNegativeInt
  answer_count: NonNegativeInt
  items: SavedAnswer[]
  next_after_position: PositiveInt | null
}

export interface ContentDocument { blocks: ContentNode[] }
export type ContentNode =
  | { type: 'paragraph' | 'table' | 'table_row' | 'table_cell'; children: ContentNode[] }
  | { type: 'text'; text: string }
  | { type: 'marked_text'; id: string; text: string; label?: string; underline?: boolean }
  | { type: 'ruby'; base: string; reading: string }
  | { type: 'blank' | 'star'; id: string; label?: string }
  | { type: 'line_break' }
  | { type: 'image'; asset_version_id: string; alt?: string }
  | { type: 'audio'; asset_version_id: string }
export type QuestionOption =
  | { position: PositiveInt; presentation: 'content'; content: ContentDocument }
  | { position: PositiveInt; presentation: 'number_only'; content: null }
export interface ExamQuestion {
  position: PositiveInt
  position_in_group: PositiveInt
  jlpt_level: JlptLevel | null
  question_type: QuestionTypeCode | null
  prompt: ContentDocument
  target_ref_id: string | null
  options: QuestionOption[]
  correct_option_position?: PositiveInt
  explanation?: string
}
export interface Stimulus {
  position: PositiveInt
  label: string | null
  content: ContentDocument
}
export interface AssetMetadata {
  id: string
  kind: 'image' | 'audio'
  media_type: string
  sha256: string /* Đúng 64 ký tự hex chữ thường. */
  byte_size: PositiveInt
}
export interface ExamGroup {
  group_position: PositiveInt
  instructions: ContentDocument
  stimuli: Stimulus[]
  questions: ExamQuestion[]
  assets: AssetMetadata[]
}
export interface SectionPage {
  exam_id: PositiveInt
  section: Section
  groups: ExamGroup[]
  next_after_group_position: PositiveInt | null
}
export interface AssetChunk {
  exam_id: PositiveInt
  asset_id: string
  offset: NonNegativeInt
  byte_size: PositiveInt
  data_base64: string /* Có thể rỗng ở EOF. */
  eof: boolean
}

/* DTO admin ngân hàng T09.2. */
export interface BankFilter extends PageRequest {
  is_active?: boolean
  topic_id?: PositiveInt
  jlpt_level?: JlptLevel | null
  question_type?: QuestionTypeCode | null
  question_difficulty?: Difficulty
}
export type BankQuestionInput = {
  position: PositiveInt
  topic_id: PositiveInt
  difficulty: Difficulty
  prompt: ContentDocument
  target_ref_id: string | null
  correct_option_position: PositiveInt
  is_active: boolean
  options: QuestionOption[]
} & ({ jlpt_level: JlptLevel; question_type: QuestionTypeCode }
  | { jlpt_level: null; question_type: null })
/** Một câu trong kho cùng hướng dẫn và ngữ liệu riêng. */
export interface BankEntryInput {
  instructions: ContentDocument
  transcript: string | null
  difficulty: Difficulty | null
  is_active: boolean
  stimuli: Stimulus[]
  question: BankQuestionInput
}
export interface BankReadiness { eligible_now: boolean; jlpt_options_valid: boolean | null }
export interface BankQuestionSummary extends BankReadiness {
  id: PositiveInt
  difficulty: Difficulty | null
  /** Độ khó câu trả về trong danh sách quản lý kho. */
  question_difficulty?: Difficulty | null
  is_active: boolean
  is_referenced: boolean
}
export type BankQuestion = BankQuestionInput & { id: PositiveInt }
export interface BankEntryDetail extends Omit<BankEntryInput, 'question'>, BankReadiness {
  id: PositiveInt
  is_referenced: boolean
  question: BankQuestion
  assets: AssetMetadata[]
}
export interface BankWriteResult {
  question_id: PositiveInt
  previous_question_id: PositiveInt | null
  created_version: boolean
}
export interface BankIssue { field: string; message: string }
export interface BankValidation { items: BankIssue[] }
export interface BankType {
  code: QuestionTypeCode
  category: Category
  position: PositiveInt
  option_count: 3 | 4
  levels: JlptLevel[]
}
export interface BankAssetChunk {
  asset_id: string
  offset: NonNegativeInt
  byte_size: PositiveInt
  data_base64: string
  eof: boolean
}
export interface BankUploadInput { kind: 'image' | 'audio'; media_type: string; byte_size: PositiveInt }
export interface BankUploadState {
  upload_id: string
  next_offset: NonNegativeInt
  byte_size: PositiveInt
  expires_at: Timestamp
}

/** Câu xem lại độc lập cùng ngữ liệu của snapshot; lựa chọn đã lưu đọc qua GET_EXAM_ANSWERS. */
export interface HistoryQuestion extends Omit<ExamQuestion, 'position_in_group' | 'correct_option_position'> {
  correct_option_position: PositiveInt
  instructions: ContentDocument
  stimuli: Stimulus[]
  assets: AssetMetadata[]
}
/** Contract xem lại câu đơn; phần đọc snapshot trên server do Quân cập nhật. */
export interface HistorySectionPage {
  exam_id: PositiveInt
  section: Section
  items: HistoryQuestion[]
  next_after_position: PositiveInt | null
}
