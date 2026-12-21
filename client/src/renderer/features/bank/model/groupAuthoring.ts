import type { BankGroupInput, BankQuestionInput, BankType, ContentDocument, ContentNode } from '@shared/models'
import { simpleText, annotateSimpleText } from './simpleText'
import { documentNodes, setQuestionType } from './authoring'
import { newQuestion } from './editor'
import { contentOptionIssues, hasDocumentContent } from './simpleText'
import { authoringPolicy } from './authoringPolicy'

export function groupQuestionIssues(q: BankQuestionInput, index: number, type: BankType, active: boolean) {
  if (!active) return []
  const prefix = `q-${index}`, issues: { field: string; message: string }[] = []
  if (authoringPolicy(type).family === 'reading' && !hasDocumentContent(q.prompt)) issues.push({ field: `${prefix}-prompt`, message: `Câu ${index + 1}: hãy nhập câu hỏi.` })
  if (q.options.length !== type.option_count) issues.push({ field: `${prefix}-options`, message: `Dạng này cần ${type.option_count} lựa chọn.` })
  issues.push(...contentOptionIssues(q, index, undefined, true))
  return issues
}
export function groupMaterialIssues(group: BankGroupInput, type?: BankType) {
  if (!group.is_active) return []
  const issues = type?.selection_unit === 'group' && group.difficulty === null ? [{ field: 'group-difficulty', message: 'Hãy chọn độ khó nhóm.' }] : []
  if (type?.category !== 'reading') return issues
  const count = group.stimuli.filter(s => hasDocumentContent(s.content)).length, required = type.code === 'reading_integrated' ? 2 : 1
  return [...issues, ...(count < required ? [{ field: 'shared', message: required === 2 ? 'Hãy nhập đủ hai ngữ liệu A/B.' : 'Hãy nhập đoạn đọc hoặc thêm tài liệu.' }] : [])]
}

/** Edit only a contiguous text run. Attachments retain their exact nodes and positions. */
export function managedText(document: ContentDocument) {
  const attachment = (node: ContentNode) => node.type === 'image' || node.type === 'audio' || node.type === 'table'
  const indices = document.blocks.flatMap((node, index) => attachment(node) ? [] : [index])
  if (indices.length && indices.at(-1)! - indices[0] + 1 !== indices.length) return null
  const start = indices[0] ?? 0, count = indices.length
  const text = { blocks: document.blocks.slice(start, start + count) }
  if (!simpleText(text)) return null
  return { text, update: (next: ContentDocument): ContentDocument => ({ ...document, blocks: [...document.blocks.slice(0, start), ...next.blocks, ...document.blocks.slice(start + count)] }) }
}
export function addLinkedBlank(group: BankGroupInput, stimulusIndex: number, start: number, end: number, id: string, type?: BankType): { group: BankGroupInput; questionIndex: number } | null {
  const stimulus = group.stimuli[stimulusIndex], managed = stimulus && managedText(stimulus.content)
  if (!managed || group.questions.some(q => q.question_type !== 'text_grammar') || documentNodes(group.instructions).some(node => 'id' in node && node.id === id)
    || group.stimuli.some(s => documentNodes(s.content).some(node => 'id' in node && node.id === id))
    || group.questions.some(q => [q.prompt, ...q.options.flatMap(o => o.presentation === 'content' ? [o.content] : [])].some(doc => documentNodes(doc).some(node => 'id' in node && node.id === id)))) return null
  const changed = annotateSimpleText(managed.text, start, end, 'blank', id)
  if (!changed) return null
  const current = group.questions[0]
  if (!current) return null
  let questionIndex = group.questions.findIndex(q => !q.target_ref_id)
  const questions = [...group.questions]
  if (questionIndex < 0) {
    questionIndex = questions.length
    const fresh = setQuestionType({ ...newQuestion(current.topic_id), position: questionIndex + 1, difficulty: current.difficulty }, current.jlpt_level, type)
    questions.push(fresh)
  }
  questions[questionIndex] = { ...questions[questionIndex], target_ref_id: id }
  return { group: { ...group, stimuli: group.stimuli.map((s, i) => i === stimulusIndex ? { ...s, content: managed.update(changed) } : s), questions }, questionIndex }
}
export function commonClassification(group: BankGroupInput): boolean {
  const first = group.questions[0]
  return !!first && group.questions.every(q => q.topic_id === first.topic_id && q.question_type === first.question_type && q.jlpt_level === first.jlpt_level)
}
export function replaceStimulusContent(group: BankGroupInput, index: number, content: ContentDocument): BankGroupInput {
  const oldIds = new Set(documentNodes(group.stimuli[index].content).flatMap(node => node.type === 'blank' ? [node.id] : []))
  const retained = new Set(documentNodes(content).flatMap(node => node.type === 'blank' ? [node.id] : []))
  return { ...group, stimuli: group.stimuli.map((s, i) => i === index ? { ...s, content } : s),
    questions: group.questions.map(q => q.question_type === 'text_grammar' && q.target_ref_id && oldIds.has(q.target_ref_id) && !retained.has(q.target_ref_id) ? { ...q, target_ref_id: null } : q) }
}
export function applyCommonClassification(group: BankGroupInput, selection: BankQuestionInput): BankGroupInput {
  return { ...group, questions: group.questions.map(q => selection.jlpt_level && selection.question_type
    ? { ...q, topic_id: selection.topic_id, jlpt_level: selection.jlpt_level, question_type: selection.question_type }
    : { ...q, topic_id: selection.topic_id, jlpt_level: null, question_type: null }) }
}
