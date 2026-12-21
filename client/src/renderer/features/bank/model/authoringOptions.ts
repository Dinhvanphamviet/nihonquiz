import type { BankQuestionInput, QuestionOption } from '@shared/models'
import { textDocument } from './editor'

export function applyOptionTemplate(question: BankQuestionInput, count: number, presentation: 'content' | 'number_only'): BankQuestionInput {
  return { ...question, correct_option_position: Math.min(question.correct_option_position, count),
    options: Array.from({ length: count }, (_, index): QuestionOption => presentation === 'number_only'
      ? { position: index + 1, presentation, content: null }
      : { position: index + 1, presentation, content: question.options[index]?.content ?? textDocument() }) }
}
export function reorderChoices(question: BankQuestionInput, next: QuestionOption[]): BankQuestionInput {
  const correct = question.options.find(option => option.position === question.correct_option_position)
  return { ...question, options: next.map((option, i) => ({ ...option, position: i + 1 })), correct_option_position: Math.max(1, next.indexOf(correct!) + 1) }
}
