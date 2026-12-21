import type { BankQuestionInput, BankType, JlptLevel } from '@shared/models'

export type BankTopic = { id: number; name: string }
const categories: Record<string, BankType['category']> = {
  'từ vựng': 'vocabulary', 'ngữ pháp': 'grammar', 'đọc hiểu': 'reading', 'nghe hiểu': 'listening',
}
export function topicCategory(name?: string): BankType['category'] | undefined {
  return name ? categories[name.normalize('NFC').trim().toLocaleLowerCase('vi')] : undefined
}
export function questionTypeChoices(types: readonly BankType[], level: JlptLevel | null, topic?: BankTopic) {
  const category = topicCategory(topic?.name)
  return types.filter(type => !!level && type.levels.includes(level) && !!category && type.category === category)
}
/** Clear incompatible catalog metadata, preserving all authored content and references. */
export function changeQuestionSelection(question: BankQuestionInput, patch: Partial<Pick<BankQuestionInput, 'jlpt_level' | 'topic_id'>>, types: readonly BankType[], topics: readonly BankTopic[]): BankQuestionInput {
  const next = { ...question, ...patch }
  const retained = questionTypeChoices(types, next.jlpt_level, topics.find(topic => topic.id === next.topic_id)).find(type => type.code === question.question_type)
  if (retained && next.jlpt_level) return { ...next, jlpt_level: next.jlpt_level, question_type: retained.code }
  return { ...next, jlpt_level: null, question_type: null }
}
