/**
 * @file wire-validation.ts
 * @brief Kiểm tra kiểu, giới hạn và quan hệ dữ liệu của request, response, event.
 */
import type { Action, EventName } from '../../shared/protocol'
import type { ExamState } from '../../shared/models'
import { isRegistrationPassword } from '../../shared/passwordPolicy'

type Check = (value: unknown) => boolean
type RecordValue = Record<string, unknown>
/**
 * @brief Nhận diện đối tượng dữ liệu khác null và không phải mảng.
 * @param v Giá trị chưa tin cậy cần kiểm tra.
 * @return true nếu giá trị có thể được kiểm tra như Record.
 */
export const record = (v: unknown): v is RecordValue => /* Bước 1: Nhận diện đối tượng dữ liệu khác null và không phải mảng. */ v !== null && typeof v === 'object' && !Array.isArray(v)
/**
 * @brief Kiểm tra thuộc tính riêng, không lấy trường từ prototype.
 * @param v Giá trị chưa tin cậy cần kiểm tra.
 * @param key Tên thuộc tính cần kiểm tra trực tiếp trên đối tượng.
 * @return true nếu record trực tiếp có key.
 */
const has = (v: RecordValue, key: string): boolean => /* Bước 1: Kiểm tra thuộc tính riêng, không lấy trường từ prototype. */ Object.hasOwn(v, key)
/**
 * @brief Tạo bộ kiểm tra các trường bắt buộc và tùy chọn của đối tượng.
 * @param fields Schema trường bắt buộc.
 * @param optional Schema trường chỉ kiểm tra khi xuất hiện.
 * @return Hàm kiểm tra object; không tự từ chối các trường dư.
 */
const shape = (fields: Record<string, Check>, optional: Record<string, Check> = {}): Check => /* Bước 1: Tạo bộ kiểm tra các trường bắt buộc và tùy chọn của đối tượng. */ v =>
  record(v) && Object.entries(fields).every(([key, check]) => has(v, key) && check(v[key]))
  && Object.entries(optional).every(([key, check]) => !has(v, key) || check(v[key]))
/**
 * @brief Kết hợp các bộ kiểm tra theo điều kiện đồng thời.
 * @param checks Danh sách bộ kiểm tra thành phần.
 * @return Hàm trả true khi tất cả checks đều đạt.
 */
const all = (...checks: Check[]): Check => /* Bước 1: Kết hợp các bộ kiểm tra theo điều kiện đồng thời. */ v => checks.every(check => check(v))
/**
 * @brief Kết hợp các bộ kiểm tra theo điều kiện lựa chọn.
 * @param checks Danh sách bộ kiểm tra thành phần.
 * @return Hàm trả true khi có ít nhất một check đạt.
 */
const either = (...checks: Check[]): Check => /* Bước 1: Kết hợp các bộ kiểm tra theo điều kiện lựa chọn. */ v => checks.some(check => check(v))
/**
 * @brief Tạo bộ kiểm tra giá trị thuộc tập literal cho phép.
 * @param values Các giá trị literal cho phép.
 * @return Hàm dùng includes để kiểm tra giá trị.
 */
const literal = (...values: unknown[]): Check => /* Bước 1: Tạo bộ kiểm tra giá trị thuộc tập literal cho phép. */ v => values.includes(v)
/**
 * @brief Tạo bộ kiểm tra mảng và phần tử với độ dài tối thiểu.
 * @param check Bộ kiểm tra cho giá trị hoặc phần tử.
 * @param minimum Số phần tử tối thiểu của mảng.
 * @return Hàm trả true khi là mảng đủ dài và mọi phần tử đạt check.
 */
const array = (check: Check, minimum = 0): Check => /* Bước 1: Tạo bộ kiểm tra mảng và phần tử với độ dài tối thiểu. */ v => Array.isArray(v) && v.length >= minimum && v.every(check)
/**
 * @brief Tạo bộ kiểm tra số nguyên an toàn trong miền đóng.
 * @param min Cận dưới bao gồm giá trị biên.
 * @param max Cận trên bao gồm giá trị biên.
 * @return Hàm kiểm tra number, safe integer và min/max.
 */
const integer = (min = 0, max = Number.MAX_SAFE_INTEGER): Check => /* Bước 1: Tạo bộ kiểm tra số nguyên an toàn trong miền đóng. */ v => typeof v === 'number' && Number.isSafeInteger(v) && v >= min && v <= max
const positive = integer(1), nonnegative = integer(), difficulty = integer(1, 5)
/**
 * @brief Cho phép null hoặc giá trị đạt một bộ kiểm tra.
 * @param check Bộ kiểm tra cho giá trị hoặc phần tử.
 * @return Bộ kiểm tra hợp của null và check.
 */
const nullable = (check: Check): Check => /* Bước 1: Cho phép null hoặc giá trị đạt một bộ kiểm tra. */ either(literal(null), check)
/**
 * @brief Kiểm tra kiểu chuỗi, cho phép chuỗi rỗng.
 * @param v Giá trị chưa tin cậy cần kiểm tra.
 * @return true nếu typeof giá trị là string.
 */
const string: Check = v => /* Bước 1: Kiểm tra kiểu chuỗi, cho phép chuỗi rỗng. */ typeof v === 'string'
/**
 * @brief Tạo bộ kiểm tra độ dài chuỗi theo byte UTF-8.
 * @param min Cận dưới bao gồm giá trị biên.
 * @param max Cận trên bao gồm giá trị biên.
 * @return Hàm trả true khi chuỗi có số byte nằm trong min/max.
 */
const text = (min = 1, max = 1048576): Check => /* Bước 1: Tạo bộ kiểm tra độ dài chuỗi theo byte UTF-8. */ v => typeof v === 'string' && Buffer.byteLength(v, 'utf8') >= min && Buffer.byteLength(v, 'utf8') <= max
/**
 * @brief Kiểm tra giá trị boolean thuần.
 * @param v Giá trị chưa tin cậy cần kiểm tra.
 * @return true nếu giá trị là boolean.
 */
const bool: Check = v => /* Bước 1: Kiểm tra giá trị boolean thuần. */ typeof v === 'boolean'
/**
 * @brief Tạo bộ kiểm tra chuỗi theo biểu thức chính quy.
 * @param expression Biểu thức chính quy cho chuỗi đầu vào.
 * @return Hàm kiểm tra kiểu string trước khi áp dụng biểu thức.
 */
const pattern = (expression: RegExp): Check => /* Bước 1: Tạo bộ kiểm tra chuỗi theo biểu thức chính quy. */ v => typeof v === 'string' && expression.test(v)
const empty = shape({})
const level = literal('N1', 'N2', 'N3', 'N4', 'N5')
const questionType = literal('kanji_reading', 'orthography', 'word_formation', 'contextual_expression',
  'paraphrase', 'usage', 'grammar_form', 'sentence_composition', 'text_grammar', 'reading_short',
  'reading_medium', 'reading_long', 'reading_integrated', 'reading_thematic', 'reading_information',
  'listening_task', 'listening_points', 'listening_outline', 'listening_utterance', 'listening_quick', 'listening_integrated')
const category = literal('vocabulary', 'grammar', 'reading', 'listening')
const status = literal('waiting', 'running', 'finished'), mode = literal('room', 'practice')
const reason = literal('manual', 'timeout', 'room_closed')
const hex = pattern(/^[0-9a-f]{64}$/)
const pageInput = shape({}, { limit: integer(1, 100), offset: nonnegative })
/**
 * @brief Tạo schema trang dữ liệu offset/limit.
 * @param item Bộ kiểm tra một mục trong trang.
 * @return Bộ kiểm tra items, limit, offset và has_more.
 */
const page = (item: Check): Check => /* Bước 1: Tạo schema trang dữ liệu offset/limit. */ shape({ items: array(item), limit: integer(1, 100), offset: nonnegative, has_more: bool })
const examId = shape({ exam_id: positive })
const quota = shape({ question_type: questionType, difficulty: nullable(difficulty), quantity: positive })
const difficultyQuotas = all(shape({ '1': nonnegative, '2': nonnegative, '3': nonnegative, '4': nonnegative, '5': nonnegative }), v => {
  const p = v as RecordValue
  const sum = ['1', '2', '3', '4', '5'].reduce<number>((n, key) => n + (p[key] as number), 0)
  return Number.isSafeInteger(sum) && sum > 0
})
const typeQuotas = all(array(quota, 1), v => {
  const sum = (v as RecordValue[]).reduce<number>((n, q) => n + (q.quantity as number), 0)
  return Number.isSafeInteger(sum)
})
/**
 * @brief Tạo schema cấu hình đề theo chiều request hoặc response.
 * @param request true với cấu hình gửi lên; false với cấu hình đầy đủ server trả về.
 * @return Bộ kiểm tra định dạng đề, thời lượng, chế độ chọn và chỉ tiêu câu hỏi.
 */
const config = (request: boolean): Check => /* Bước 1: Tạo schema cấu hình đề theo chiều request hoặc response. */ all(shape({
  exam_format: literal('custom', 'jlpt'), selection_mode: literal('total', 'by_type'), topic_id: nullable(positive), jlpt_level: nullable(level)
}), v => {
  // Bước 1: Sau schema trường cơ bản, kiểm tra quan hệ định dạng đề và thời lượng.
  const p = v as RecordValue
  if (p.exam_format === 'jlpt') {
    if (!level(p.jlpt_level) || p.selection_mode !== 'total') return false
    if (request ? has(p, 'duration_seconds') : !positive(p.duration_seconds)) return false
  } else if (!positive(p.duration_seconds)) return false
  // Bước 2: Chỉ nhận đúng loại chỉ tiêu của selection_mode, tránh trộn quota độ khó và dạng bài.
  return p.selection_mode === 'total'
    ? !has(p, 'type_quotas') && difficultyQuotas(p.difficulty_quotas)
    : p.exam_format === 'custom' && level(p.jlpt_level) && !has(p, 'difficulty_quotas') && typeQuotas(p.type_quotas)
})
/**
 * @brief Kiểm tra đệ quy một nút nội dung câu hỏi.
 * @param v Giá trị chưa tin cậy cần kiểm tra.
 * @return true nếu loại nút và các trường tương ứng hợp lệ.
 */
const node: Check = v => {
  // Bước 1: Yêu cầu đầu vào là record trước khi đọc loại nút.
  if (!record(v)) return false
  // Bước 2: Chọn schema theo type; kiểm tra children đệ quy, tham chiếu media hoặc nội dung văn bản.
  switch (v.type) {
    case 'paragraph': case 'table': case 'table_row': case 'table_cell': return shape({ children: array(node) })(v)
    case 'text': return shape({ text: string })(v)
    case 'marked_text': return shape({ id: text(), text: string }, { label: string, underline: bool })(v)
    case 'ruby': return shape({ base: string, reading: string })(v)
    case 'blank': case 'star': return shape({ id: text() }, { label: string })(v)
    case 'line_break': return true
    case 'image': return shape({ asset_version_id: text() }, { alt: string })(v)
    case 'audio': return shape({ asset_version_id: text() })(v)
    default: return false
  }
}
const document = shape({ blocks: array(node) })
const stimulus = shape({ position: positive, label: nullable(string), content: document })
const option = either(shape({ position: positive, presentation: literal('content'), content: document }),
  shape({ position: positive, presentation: literal('number_only'), content: literal(null) }))
const questionLevel = either(shape({ jlpt_level: level, question_type: questionType }), shape({ jlpt_level: literal(null), question_type: literal(null) }))
const bankQuestion = all(shape({ position: positive, topic_id: positive, difficulty, prompt: document,
  target_ref_id: nullable(string), correct_option_position: positive, is_active: bool, options: array(option) }), questionLevel)
const bankEntry = shape({ instructions: document, transcript: nullable(string), difficulty: nullable(difficulty),
  is_active: bool, stimuli: array(stimulus), question: all(bankQuestion, shape({ position: literal(1) })) })
const asset = shape({ id: text(), kind: literal('image', 'audio'), media_type: text(), sha256: hex, byte_size: positive })
const topic = shape({ id: positive, name: text() })
const user = shape({ id: positive, username: string, display_name: string, role: literal('user', 'admin') })
const result = all(shape({ exam_id: positive, user_id: positive, mode, room_code: nullable(text()), started_at: nonnegative,
  submitted_at: nonnegative, submit_reason: reason, correct_count: nonnegative, question_count: positive }), v => {
  const p = v as RecordValue
  return (p.correct_count as number) <= (p.question_count as number) && (p.mode === 'room' ? text()(p.room_code) : p.room_code === null)
})
const roomResult = all(result, shape({ mode: literal('room'), room_code: text(), display_name: string }))
const section = shape({ position: positive, section_code: literal('custom', 'knowledge_reading', 'vocabulary', 'grammar_reading', 'listening'),
  duration_seconds: positive, start_offset_seconds: nonnegative })
const attempt = shape({ joined_at: nonnegative, submitted_at: nullable(nonnegative), submit_reason: nullable(reason), answer_count: nonnegative, answers_revision: nonnegative })
const exam = all(shape({ exam_id: positive, mode, status, config: config(false), question_count: nullable(positive), created_at: nonnegative,
  started_at: nullable(nonnegative), deadline_at: nullable(nonnegative), closed_at: nullable(nonnegative), sections: array(section),
  current_section_position: nullable(positive), attempt, result: nullable(result) }), v => {
  // Bước 1: Đối chiếu trạng thái nộp với lý do nộp và sự có mặt của result.
  const p = v as ExamState
  const submitted = p.attempt.submitted_at !== null
  if (submitted !== (p.attempt.submit_reason !== null) || submitted !== (p.result !== null)) return false
  // Bước 2: Kiểm tra tổng số câu theo cấu hình và số đáp án không vượt số câu của đề.
  if (p.config.selection_mode === 'total') {
    const quotas = p.config.difficulty_quotas
    const total = (['1', '2', '3', '4', '5'] as const).reduce((sum, key) => sum + quotas[key], 0)
    if (p.question_count !== total) return false
  } else if ((p.status === 'waiting') !== (p.question_count === null)) return false
  if (p.question_count !== null && p.attempt.answer_count > p.question_count) return false

  // Bước 3: Với waiting, chưa được có mốc bắt đầu/kết thúc, phần thi hoặc dữ liệu đã nộp.
  if (p.status === 'waiting') {
    return p.started_at === null && p.deadline_at === null && p.closed_at === null
      && p.current_section_position === null && p.sections.length === 0 && !submitted && p.attempt.answer_count === 0
  }
  // Bước 4: Với bài đã bắt đầu, kiểm tra deadline, phần đang thi và điều kiện running/finished.
  if (p.started_at === null || p.deadline_at === null || p.started_at < p.created_at || p.sections.length === 0) return false
  const deadline = p.started_at + p.config.duration_seconds
  if (!Number.isSafeInteger(deadline) || p.deadline_at !== deadline) return false
  if (p.status === 'running') {
    if (p.closed_at !== null || !p.sections.some(item => item.position === p.current_section_position)) return false
    if (p.mode === 'practice' && submitted) return false
  } else if (p.closed_at === null || p.closed_at < p.started_at || p.current_section_position !== null || !submitted) return false

  // Bước 5: Nếu có result, các ID, chế độ, số câu và mốc nộp phải khớp bài/attempt.
  if (p.result !== null) {
    return p.result.exam_id === p.exam_id && p.result.mode === p.mode
      && p.result.started_at === p.started_at && p.result.question_count === p.question_count
      && p.result.submitted_at === p.attempt.submitted_at && p.result.submit_reason === p.attempt.submit_reason
      && p.result.submitted_at >= p.started_at
  }
  return true
})
/**
 * @brief Tạo bộ kiểm tra bài đã bắt đầu theo chế độ.
 * @param examMode Chế độ room hoặc practice cần có trong phản hồi bắt đầu bài.
 * @return Bộ kiểm tra exam hợp lệ, đúng mode và status running.
 */
const startedExam = (examMode: ExamState['mode']): Check => /* Bước 1: Tạo bộ kiểm tra bài đã bắt đầu theo chế độ. */ all(exam, shape({ mode: literal(examMode), status: literal('running') }))
const room = shape({ exam_id: positive, room_code: text(), owner_id: positive, owner_name: string, status,
  member_count: positive, question_count: nullable(positive), duration_seconds: positive, deadline_at: nullable(nonnegative),
  exam_format: literal('custom', 'jlpt'), jlpt_level: nullable(level), selection_mode: literal('total', 'by_type') })
const member = shape({ user_id: positive, display_name: string, is_owner: bool, joined_at: nonnegative, submitted_at: nullable(nonnegative) })
const availableType = shape({ question_type: questionType, category, selection_unit: literal('question', 'group'), available_count: positive,
  level_1_count: nonnegative, level_2_count: nonnegative, level_3_count: nonnegative, level_4_count: nonnegative, level_5_count: nonnegative, unrated_count: nonnegative })
const savedAnswer = shape({ position: positive, selected_option_position: positive })
const examQuestion = shape({ position: positive, position_in_group: positive, jlpt_level: nullable(level), question_type: nullable(questionType),
  prompt: document, target_ref_id: nullable(string), options: array(option) }, { correct_option_position: positive, explanation: string })
const group = shape({ group_position: positive, instructions: document, stimuli: array(stimulus), questions: array(examQuestion), assets: array(asset) })
/**
 * @brief Kiểm tra chunk base64 có giới hạn và biểu diễn chuẩn.
 * @param v Giá trị chưa tin cậy cần kiểm tra.
 * @return true nếu cú pháp, kích thước và chuyển đổi round-trip đều hợp lệ.
 */
const base64: Check = v => {
  // Bước 1: Kiểm tra kiểu chuỗi, độ dài tối đa 65536 ký tự, bội số bốn và padding.
  if (typeof v !== 'string' || v.length > 65536 || v.length % 4 !== 0
    || !/^(?:[A-Za-z0-9+/]{4})*(?:[A-Za-z0-9+/]{2}==|[A-Za-z0-9+/]{3}=)?$/.test(v)) return false
  // Bước 2: Giải mã rồi mã hóa lại để từ chối biểu diễn base64 không chuẩn.
  return Buffer.from(v, 'base64').toString('base64') === v
}
const chunk = shape({ asset_id: text(), offset: nonnegative, byte_size: positive, data_base64: base64, eof: bool })
const readiness = shape({ eligible_now: bool, jlpt_options_valid: nullable(bool) })
const bankSummary = all(shape({ id: positive, difficulty: nullable(difficulty), is_active: bool, is_referenced: bool }, { question_difficulty: nullable(difficulty) }), readiness)
const bankDetail = all(shape({ id: positive, instructions: document, transcript: nullable(string), difficulty: nullable(difficulty), is_active: bool,
  is_referenced: bool, stimuli: array(stimulus), question: all(bankQuestion, shape({ id: positive })), assets: array(asset) }), readiness)
const bankWrite = shape({ question_id: positive, previous_question_id: nullable(positive), created_version: bool })
const uploadState = shape({ upload_id: text(), next_offset: nonnegative, byte_size: positive, expires_at: nonnegative })
const bankType = shape({ code: questionType, category, position: positive, option_count: literal(3, 4), levels: array(level) })
const uploadId = shape({ upload_id: text() })
const assetInput = shape({ asset_id: text(), offset: nonnegative }, { length: integer(1, 49152) })
const credentials = shape({ username: pattern(/^[A-Za-z0-9_-]{3,32}$/), password: text(8, 128) })

export const requestChecks: Record<Action, Check> = {
  HELLO: shape({ client_name: text(1, 64), client_version: text(1, 64) }), PING: empty,
  REGISTER: all(credentials, shape({ display_name: text(), password: isRegistrationPassword })), LOGIN: credentials,
  RESUME_SESSION: shape({ resume_token: hex }), LOGOUT: empty, GET_PROFILE: empty,
  UPDATE_PROFILE: shape({ display_name: text() }), LIST_TOPICS: pageInput,
  LIST_QUESTION_TYPES: all(pageInput, shape({ jlpt_level: level, topic_id: nullable(positive) })),
  CREATE_ROOM: shape({ config: config(true) }), LIST_ROOMS: all(pageInput, shape({}, { status })),
  JOIN_ROOM: shape({ room_code: text() }), GET_ROOM: examId, LIST_ROOM_MEMBERS: all(examId, pageInput),
  LEAVE_ROOM: examId, START_ROOM: examId, CLOSE_ROOM: examId, GET_ROOM_RESULTS: all(examId, pageInput),
  START_PRACTICE: shape({ config: config(true) }), LIST_MY_EXAMS: all(pageInput, shape({}, { status })), GET_EXAM: examId,
  GET_EXAM_ANSWERS: all(examId, shape({ answers_revision: nonnegative }, { after_position: nonnegative, limit: integer(1, 100) })),
  GET_EXAM_SECTION: v => record(v) && (v.review === true
    ? !has(v, 'after_group_position') && all(examId, shape({ section_position: positive, review: literal(true) }, { after_position: nonnegative, limit: integer(1, 100) }))(v)
    : !has(v, 'after_position') && all(examId, shape({ section_position: positive }, { after_group_position: nonnegative, limit: integer(1, 10), review: literal(false) }))(v)),
  GET_ASSET: all(examId, assetInput, shape({}, { review: bool })), UPDATE_ANSWER: all(examId, savedAnswer),
  CLEAR_ANSWER: all(examId, shape({ position: positive })), SUBMIT_EXAM: examId,
  GET_HISTORY: all(pageInput, shape({}, { mode })), BANK_LIST_TOPICS: pageInput,
  BANK_GET_TYPE_CATALOG: empty,
  BANK_LIST_QUESTIONS: all(v => record(v) && !has(v, 'entry_kind') && !has(v, 'group_difficulty'), pageInput, shape({}, { is_active: bool, topic_id: positive, jlpt_level: nullable(level),
    question_type: nullable(questionType), question_difficulty: difficulty })),
  BANK_GET_QUESTION: shape({ question_id: positive }), BANK_CREATE_QUESTION: shape({ entry: bankEntry }),
  BANK_UPDATE_QUESTION: shape({ question_id: positive, entry: bankEntry }), BANK_SET_QUESTION_ACTIVE: shape({ question_id: positive, is_active: bool }),
  BANK_LIST_ASSETS: pageInput, BANK_GET_ASSET_CHUNK: assetInput,
  BANK_UPLOAD_BEGIN: shape({ kind: literal('image', 'audio'), media_type: text(), byte_size: positive }),
  BANK_UPLOAD_CHUNK: all(uploadId, shape({ offset: nonnegative, data_base64: all(text(4, 65536), base64) })),
  BANK_UPLOAD_FINISH: uploadId, BANK_UPLOAD_ABORT: uploadId
}

export const responseChecks: Record<Action, Check> = {
  HELLO: shape({ protocol_version: literal(1), max_frame_bytes: literal(1048576), heartbeat_interval_seconds: literal(20), idle_timeout_seconds: literal(60) }),
  PING: empty, REGISTER: shape({ user }), LOGIN: shape({ user, session: shape({ resume_token: hex, expires_at: nonnegative }) }),
  RESUME_SESSION: all(shape({ user, session: all(shape({ expires_at: nonnegative }), v => record(v) && !has(v, 'resume_token')) })),
  LOGOUT: empty, GET_PROFILE: shape({ user }), UPDATE_PROFILE: shape({ user }), LIST_TOPICS: page(topic),
  LIST_QUESTION_TYPES: page(availableType), CREATE_ROOM: shape({ room, config: config(false) }), LIST_ROOMS: page(room),
  JOIN_ROOM: shape({ room }), GET_ROOM: shape({ room, config: config(false) }), LIST_ROOM_MEMBERS: page(member),
  LEAVE_ROOM: examId, START_ROOM: shape({ exam: startedExam('room') }), CLOSE_ROOM: shape({ exam_id: positive, closed_at: nonnegative }),
  GET_ROOM_RESULTS: all(page(roomResult), shape({ exam_id: positive, question_count: positive })), START_PRACTICE: shape({ exam: startedExam('practice') }),
  LIST_MY_EXAMS: page(shape({ exam_id: positive, mode, room_code: nullable(text()), status, started_at: nullable(nonnegative), deadline_at: nullable(nonnegative), submitted_at: nullable(nonnegative) })),
  GET_EXAM: shape({ exam }), GET_EXAM_ANSWERS: shape({ exam_id: positive, answers_revision: nonnegative, answer_count: nonnegative, items: array(savedAnswer), next_after_position: nullable(positive) }),
  GET_EXAM_SECTION: v => (shape({ exam_id: positive, section, groups: array(group), next_after_group_position: nullable(positive) }))(v) || shape({ exam_id: positive, section,
    items: array(shape({ position: positive, jlpt_level: nullable(level), question_type: nullable(questionType), prompt: document,
      target_ref_id: nullable(string), options: array(option), correct_option_position: positive,
      instructions: document, stimuli: array(stimulus), assets: array(asset) }, { explanation: string })),
    next_after_position: nullable(positive) })(v),
  GET_ASSET: all(examId, chunk), UPDATE_ANSWER: all(examId, savedAnswer, shape({ answers_revision: nonnegative })),
  CLEAR_ANSWER: shape({ exam_id: positive, position: positive, selected_option_position: literal(null), answers_revision: nonnegative }),
  SUBMIT_EXAM: shape({ result }), GET_HISTORY: page(result),
  BANK_LIST_TOPICS: page(topic),
  BANK_GET_TYPE_CATALOG: shape({ items: array(bankType) }),
  BANK_LIST_QUESTIONS: page(bankSummary), BANK_GET_QUESTION: shape({ entry: bankDetail }), BANK_CREATE_QUESTION: bankWrite,
  BANK_UPDATE_QUESTION: bankWrite, BANK_SET_QUESTION_ACTIVE: shape({ entry: bankSummary }), BANK_LIST_ASSETS: page(asset),
  BANK_GET_ASSET_CHUNK: chunk, BANK_UPLOAD_BEGIN: uploadState, BANK_UPLOAD_CHUNK: uploadState,
  BANK_UPLOAD_FINISH: shape({ asset }), BANK_UPLOAD_ABORT: empty
}

export const eventChecks: Record<EventName, Check> = {
  ROOM_LIST_UPDATED: empty, ROOM_UPDATED: examId,
  EXAM_STARTED: shape({ exam_id: positive, started_at: nonnegative, deadline_at: nonnegative }),
  SECTION_CHANGED: shape({ exam_id: positive, section_position: positive, section_started_at: nonnegative, section_deadline_at: nonnegative }),
  ATTEMPT_UPDATED: shape({ exam_id: positive, answers_revision: nonnegative }), ATTEMPT_SUBMITTED: shape({ result }),
  EXAM_CLOSED: shape({ exam_id: positive, closed_at: nonnegative, reason: literal('timeout', 'room_closed', 'practice_submitted') }),
  SESSION_ENDED: shape({ reason: literal('expired', 'revoked', 'replaced') })
}
