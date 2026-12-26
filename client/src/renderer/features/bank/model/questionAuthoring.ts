import type { BankEntryInput, BankQuestionInput, BankType, ContentDocument } from '@shared/models'
import { simpleText, annotateSimpleText, contentOptionIssues, hasDocumentContent } from './simpleText'
import { documentNodes } from './authoring'
import { authoringPolicy } from './authoringPolicy'

export function questionIssues(q: BankQuestionInput, index: number, type: BankType, active: boolean) {
  if (!active) return []
  const prefix = `q-${index}`, issues: { field: string; message: string }[] = []
  if (authoringPolicy(type).family === 'reading' && !hasDocumentContent(q.prompt)) issues.push({ field: `${prefix}-prompt`, message: `Câu ${index + 1}: hãy nhập câu hỏi.` })
  if (q.options.length !== type.option_count) issues.push({ field: `${prefix}-options`, message: `Dạng này cần ${type.option_count} lựa chọn.` })
  issues.push(...contentOptionIssues(q, index, undefined, true))
  return issues
}
export function materialIssues(entry: BankEntryInput, type?: BankType) {
  if (!entry.is_active || type?.category !== 'reading') return []
  const count = entry.stimuli.filter(s => hasDocumentContent(s.content)).length, required = type.code === 'reading_integrated' ? 2 : 1
  return count < required ? [{ field: 'shared', message: required === 2 ? 'Hãy nhập đủ hai ngữ liệu A/B.' : 'Hãy nhập đoạn đọc hoặc thêm tài liệu.' }] : []
}

/** Chỉ sửa một đoạn văn bản liền nhau. Giữ nguyên nút và vị trí tệp đính kèm. */
export function managedText(document: ContentDocument) {
  const indices = document.blocks.flatMap((node, index) =>
    node.type === 'image' || node.type === 'audio' || node.type === 'table' ? [] : [index])
  if (indices.length && indices.at(-1)! - indices[0] + 1 !== indices.length) return null
  const start = indices[0] ?? 0, count = indices.length
  const text = { blocks: document.blocks.slice(start, start + count) }
  if (!simpleText(text)) return null
  return { text, update: (next: ContentDocument): ContentDocument => ({ ...document, blocks: [...document.blocks.slice(0, start), ...next.blocks, ...document.blocks.slice(start + count)] }) }
}
/** Gắn một ô trống vào câu hiện tại, giữ nguyên ngữ liệu của câu. */
export function addLinkedBlank(entry: BankEntryInput, stimulusIndex: number, start: number, end: number, id: string): BankEntryInput | null {
  const stimulus = entry.stimuli[stimulusIndex], managed = stimulus && managedText(stimulus.content)
  const question = entry.question
  // Từ chối tài liệu phức tạp, câu đã có liên kết hoặc ID trùng để tránh mất tham chiếu.
  if (!managed || question.question_type !== 'text_grammar' || question.target_ref_id
    || [entry.instructions, ...entry.stimuli.map(item => item.content), question.prompt,
      ...question.options.flatMap(option => option.presentation === 'content' ? [option.content] : [])]
      .some(document => documentNodes(document).some(node => 'id' in node && node.id === id))) return null
  const changed = annotateSimpleText(managed.text, start, end, 'blank', id)
  // Vùng chọn không hợp lệ giữ nguyên bản soạn hiện tại.
  if (!changed) return null
  return { ...entry, question: { ...question, target_ref_id: id },
    stimuli: entry.stimuli.map((item, i) => i === stimulusIndex ? { ...item, content: managed.update(changed) } : item) }
}
/** Xóa liên kết nếu ô trống bị bỏ, giữ nguyên nội dung câu và các lựa chọn. */
export function replaceStimulusContent(entry: BankEntryInput, index: number, content: ContentDocument): BankEntryInput {
  const oldIds = new Set(documentNodes(entry.stimuli[index].content).flatMap(node => node.type === 'blank' ? [node.id] : []))
  const retained = new Set(documentNodes(content).flatMap(node => node.type === 'blank' ? [node.id] : []))
  const question = entry.question
  return { ...entry, stimuli: entry.stimuli.map((s, i) => i === index ? { ...s, content } : s),
    question: question.question_type === 'text_grammar' && question.target_ref_id
      && oldIds.has(question.target_ref_id) && !retained.has(question.target_ref_id)
      ? { ...question, target_ref_id: null } : question }
}
