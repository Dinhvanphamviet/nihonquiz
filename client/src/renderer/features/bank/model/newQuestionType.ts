import type { BankEntryInput, BankQuestionInput, BankType } from '@shared/models'
import { setQuestionType } from './authoring'
import { newQuestion } from './editor'
import { hasDocumentContent } from './simpleText'

export function hasUnsavedTypeContent(entry: BankEntryInput): boolean {
  const q = entry.question
  return (hasDocumentContent(q.prompt) || q.correct_option_position !== 1
    || q.options.some(option => option.presentation === 'content' && hasDocumentContent(option.content))
    || (hasDocumentContent(entry.instructions) || entry.stimuli.length > 0 || !!entry.transcript))
}

/** Chỉ áp dụng cho câu mới chưa lưu. Câu đã lưu đi theo luồng chỉnh sửa giữ nội dung hiện có. */
export function resetUnsavedQuestionType(entry: BankEntryInput, selection: BankQuestionInput, type?: BankType): BankEntryInput {
  const fresh = setQuestionType({ ...newQuestion(selection.topic_id), position: selection.position, difficulty: selection.difficulty, is_active: selection.is_active }, selection.jlpt_level, type)
  return { ...entry,
    instructions: { blocks: [] }, stimuli: [], transcript: null, difficulty: null, is_active: false,
    question: fresh,
  }
}
