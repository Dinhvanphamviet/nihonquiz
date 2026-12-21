import type { JlptLevel, QuestionTypeCode } from '@shared/models'
import type { ExamConfigInput } from '@shared/protocol'
// Thời lượng xem trước theo jlpt_test_sections của schema v6; server chốt cấu hình khi tạo phòng.
export const jlptSectionMinutes: Record<JlptLevel, readonly number[]> = {
  N5: [20, 40, 30], N4: [25, 55, 35], N3: [30, 70, 40], N2: [105, 50], N1: [110, 55],
}
export const jlptDurationMinutes = Object.fromEntries(Object.entries(jlptSectionMinutes)
  .map(([level, minutes]) => [level, minutes.reduce((total, value) => total + value, 0)])) as Record<JlptLevel, number>
export const typeNames: Record<QuestionTypeCode, string> = {
  kanji_reading: 'Cách đọc Kanji', orthography: 'Cách viết', word_formation: 'Cấu tạo từ',
  contextual_expression: 'Từ trong ngữ cảnh', paraphrase: 'Diễn đạt tương đương', usage: 'Cách dùng từ',
  grammar_form: 'Ngữ pháp', sentence_composition: 'Sắp xếp câu', text_grammar: 'Ngữ pháp văn bản',
  reading_short: 'Đọc đoạn ngắn', reading_medium: 'Đọc đoạn vừa', reading_long: 'Đọc đoạn dài',
  reading_integrated: 'Đọc tổng hợp', reading_thematic: 'Đọc theo chủ đề', reading_information: 'Tìm thông tin',
  listening_task: 'Nghe nhiệm vụ', listening_points: 'Nghe ý chính', listening_outline: 'Nghe khái quát',
  listening_utterance: 'Chọn lời thoại', listening_quick: 'Phản hồi nhanh', listening_integrated: 'Nghe tổng hợp',
}
export type ConfigDraft = {
  kind: 'custom_total' | 'jlpt_total' | 'custom_by_type'; level: JlptLevel | 'all';
  topic: string; minutes: string; quotas: string[];
  types: { question_type: QuestionTypeCode; difficulty: string; quantity: string }[]
}
export const initialConfig: ConfigDraft = { kind: 'custom_total', level: 'N5', topic: 'all', minutes: '30', quotas: ['5', '0', '0', '0', '0'], types: [] }
function integer(value: string, minimum = 0): number {
  if (!/^\d+$/.test(value)) throw new Error('Vui lòng nhập số nguyên hợp lệ cho số lượng và thời lượng.')
  const number = Number(value)
  if (!Number.isSafeInteger(number) || number < minimum) throw new Error('Số lượng hoặc thời lượng không hợp lệ. Vui lòng kiểm tra lại.')
  return number
}
export function buildRoomConfig(draft: ConfigDraft): ExamConfigInput {
  const jlpt_level = draft.level === 'all' ? null : draft.level
  const topic_id = draft.topic === 'all' ? null : integer(draft.topic, 1)
  if (draft.kind !== 'custom_total' && !jlpt_level) throw new Error('Vui lòng chọn trình độ cho cấu hình này.')
  const duration_seconds = draft.kind === 'jlpt_total' ? 0 : integer(draft.minutes, 1) * 60
  if (!Number.isSafeInteger(duration_seconds)) throw new Error('Thời lượng quá lớn. Vui lòng chọn lại.')
  if (draft.kind === 'custom_by_type') {
    const pairs = new Set<string>()
    if (!draft.types.length) throw new Error('Hãy thêm ít nhất một dạng câu hỏi.')
    const type_quotas = draft.types.map(row => {
      const difficulty = row.difficulty === 'any' ? null : integer(row.difficulty, 1)
      if (difficulty !== null && difficulty > 5) throw new Error('Vui lòng chọn độ khó từ 1 đến 5.')
      const pair = `${row.question_type}:${difficulty}`
      if (pairs.has(pair)) throw new Error('Một dạng câu hỏi và độ khó chỉ được xuất hiện một lần.')
      pairs.add(pair)
      return { question_type: row.question_type, difficulty: difficulty as 1 | 2 | 3 | 4 | 5 | null, quantity: integer(row.quantity, 1) }
    })
    if (!Number.isSafeInteger(type_quotas.reduce((sum, row) => sum + row.quantity, 0))) throw new Error('Tổng số lượng quá lớn. Vui lòng giảm lại.')
    return { exam_format: 'custom', selection_mode: 'by_type', jlpt_level: jlpt_level!, topic_id, duration_seconds, type_quotas }
  }
  const values = draft.quotas.map(value => integer(value))
  const total = values.reduce((sum, value) => sum + value, 0)
  if (values.length !== 5 || !Number.isSafeInteger(total) || total <= 0) throw new Error('Tổng số câu phải lớn hơn 0 và là số hợp lệ.')
  const difficulty_quotas = { '1': values[0], '2': values[1], '3': values[2], '4': values[3], '5': values[4] }
  return draft.kind === 'jlpt_total'
    ? { exam_format: 'jlpt', selection_mode: 'total', jlpt_level: jlpt_level!, topic_id, difficulty_quotas }
    : { exam_format: 'custom', selection_mode: 'total', jlpt_level, topic_id, duration_seconds, difficulty_quotas }
}
