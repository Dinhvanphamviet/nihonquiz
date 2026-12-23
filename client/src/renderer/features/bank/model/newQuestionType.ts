import type { BankGroupInput, BankQuestionInput, BankType } from '@shared/models'
import { setQuestionType } from './authoring'
import { newQuestion } from './editor'
import { hasDocumentContent } from './simpleText'

export function hasUnsavedTypeContent(group: BankGroupInput, index: number): boolean {
  const q = group.questions[index]
  return !!q && (hasDocumentContent(q.prompt) || q.correct_option_position !== 1
    || q.options.some(option => option.presentation === 'content' && hasDocumentContent(option.content))
    || group.questions.length === 1 && (hasDocumentContent(group.instructions) || group.stimuli.length > 0 || !!group.transcript))
}

/** Chỉ áp dụng cho câu mới chưa lưu. Nhóm đã lưu đi theo luồng chỉnh sửa giữ nội dung hiện có. */
export function resetUnsavedQuestionType(group: BankGroupInput, index: number, selection: BankQuestionInput, type?: BankType): BankGroupInput {
  const fresh = setQuestionType({ ...newQuestion(selection.topic_id), position: selection.position, difficulty: selection.difficulty, is_active: selection.is_active }, selection.jlpt_level, type)
  return { ...group,
    ...(group.questions.length === 1 ? { instructions: { blocks: [] }, stimuli: [], transcript: null, difficulty: null, is_active: false } : {}),
    questions: group.questions.map((q, i) => i === index ? fresh : q),
  }
}
