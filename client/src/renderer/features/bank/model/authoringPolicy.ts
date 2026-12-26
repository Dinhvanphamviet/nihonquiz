import type { BankType, QuestionTypeCode } from '@shared/models'

export type AuthoringFamily = 'text' | 'composition' | 'cloze' | 'reading' | 'listening-choice' | 'listening-numbered'
export type AuthoringPolicy = {
  family: AuthoringFamily
  variant: 'marked' | 'blank' | 'usage' | 'star' | 'cloze' | 'passage' | 'comparison' | 'information' | 'task' | 'points' | 'integrated' | 'outline' | 'picture' | 'quick' | 'custom'
  defaultPresentation: 'content' | 'number_only'
  promptImage: boolean
  promptAudio: boolean
  choiceImage: boolean
}
const text = (variant: 'marked' | 'blank' | 'usage'): AuthoringPolicy => ({ family: 'text', variant, defaultPresentation: 'content', promptImage: false, promptAudio: false, choiceImage: false })
const reading = (variant: 'passage' | 'comparison' | 'information'): AuthoringPolicy => ({ family: 'reading', variant, defaultPresentation: 'content', promptImage: true, promptAudio: false, choiceImage: true })
const listening = (family: 'listening-choice' | 'listening-numbered', variant: 'task' | 'points' | 'integrated' | 'outline' | 'picture' | 'quick'): AuthoringPolicy => ({ family, variant, defaultPresentation: family === 'listening-numbered' ? 'number_only' : 'content', promptImage: variant !== 'quick' && variant !== 'outline', promptAudio: true, choiceImage: family === 'listening-choice' })

/** Quy tắc này dùng cho giao diện. Cấp độ và số lựa chọn lấy từ catalog kho; đơn vị ghép đề không thuộc form này. */
export const authoringPolicies = {
  kanji_reading: text('marked'), orthography: text('marked'), word_formation: text('blank'),
  contextual_expression: text('blank'), paraphrase: text('marked'), usage: text('usage'), grammar_form: text('blank'),
  sentence_composition: { ...text('blank'), family: 'composition', variant: 'star' },
  text_grammar: { ...text('blank'), family: 'cloze', variant: 'cloze' },
  reading_short: reading('passage'), reading_medium: reading('passage'), reading_long: reading('passage'),
  reading_integrated: reading('comparison'), reading_thematic: reading('passage'), reading_information: reading('information'),
  listening_task: listening('listening-choice', 'task'), listening_points: listening('listening-choice', 'points'),
  listening_integrated: listening('listening-choice', 'integrated'), listening_outline: listening('listening-numbered', 'outline'),
  listening_utterance: listening('listening-numbered', 'picture'), listening_quick: listening('listening-numbered', 'quick'),
} satisfies Record<QuestionTypeCode, AuthoringPolicy>

export function authoringPolicy(type?: Pick<BankType, 'code'>): AuthoringPolicy {
  return type ? authoringPolicies[type.code] : { family: 'text', variant: 'custom', defaultPresentation: 'content', promptImage: true, promptAudio: true, choiceImage: true }
}
