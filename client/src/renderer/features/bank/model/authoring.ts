import { topicCategory, type BankTopic } from './questionClassification'
import type { BankGroupInput, BankQuestionInput, BankType, ContentDocument, ContentNode, JlptLevel } from '@shared/models'
import { plainTextContent, textDocument } from './editor'
import { authoringPolicy } from './authoringPolicy'

export function documentNodes(document: ContentDocument): ContentNode[] {
  const result: ContentNode[] = [], pending = [...document.blocks].reverse()
  while (pending.length) {
    const node = pending.pop()!
    result.push(node)
    if ('children' in node) pending.push(...[...node.children].reverse())
  }
  return result
}
export function setQuestionType(question: BankQuestionInput, level: JlptLevel | null, type: BankType | undefined): BankQuestionInput {
  const next = { ...question, ...(level && type ? { jlpt_level: level, question_type: type.code } : { jlpt_level: null, question_type: null }) } as BankQuestionInput
  // Only empty new choices may be normalized automatically. Existing answers/rich content stay intact.
  if (type && question.options.every(option => option.presentation === 'content' && plainTextContent(option.content) === '')) {
    next.options = Array.from({ length: type.option_count }, (_, index) => authoringPolicy(type).defaultPresentation === 'number_only'
      ? { position: index + 1, presentation: 'number_only' as const, content: null }
      : { position: index + 1, presentation: 'content' as const, content: textDocument() })
    next.correct_option_position = Math.min(question.correct_option_position, type.option_count)
  }
  return next
}
export function referenceChoices(group: BankGroupInput, question: BankQuestionInput) {
  const sources = question.question_type === 'text_grammar' ? group.stimuli.map((s, i) => ({ document: s.content, label: `Đoạn ${i + 1}` }))
    : question.question_type === 'sentence_composition' ? [{ document: question.prompt, label: 'Câu hỏi' }]
    : [{ document: question.prompt, label: 'Câu hỏi' }, ...group.stimuli.map((s, i) => ({ document: s.content, label: `Ngữ liệu ${i + 1}` }))]
  return sources.flatMap(source => documentNodes(source.document).filter(node =>
    question.question_type === 'sentence_composition' ? node.type === 'star'
      : question.question_type === 'text_grammar' ? node.type === 'blank' : ['blank', 'star', 'marked_text'].includes(node.type)
  ).map((node, index) => ({ value: 'id' in node ? node.id : '', label: `${source.label} · ${node.type === 'star' ? '★' : node.type === 'blank' ? 'Ô trống' : 'Từ gạch chân'} ${index + 1}${'text' in node && node.text ? `: ${node.text}` : ''}` })))
}
export function addCompositionSlots(prompt: ContentDocument, ids: readonly string[]): ContentDocument {
  if (ids.length !== 4 || new Set(ids).size !== 4) throw new Error('Four unique IDs required')
  return { ...prompt, blocks: [...prompt.blocks, { type: 'paragraph', children: ids.map((id, index) => ({ type: index === 2 ? 'star' : 'blank', id })) }] }
}
export function compositionSlots(prompt: ContentDocument) {
  const nodes = documentNodes(prompt).filter((node): node is Extract<ContentNode, { type: 'blank' | 'star' }> => node.type === 'blank' || node.type === 'star')
  // A visual selector is safe only when the canonical four slots share the same parent.
  const containers = [prompt.blocks, ...documentNodes(prompt).filter(node => 'children' in node).map(node => 'children' in node ? node.children : [])]
  return nodes.length === 4 && containers.some(children => nodes.every(node => children.includes(node))) ? nodes : []
}
export function chooseStar(prompt: ContentDocument, id: string): ContentDocument {
  const slots = compositionSlots(prompt), ids = slots.map(node => node.id)
  if (!ids.includes(id)) return prompt
  const map = (nodes: ContentNode[]): ContentNode[] => nodes.map(node => {
    if ((node.type === 'blank' || node.type === 'star') && ids.includes(node.id)) {
      const next: ContentNode = { ...node, type: node.id === id ? 'star' : 'blank' }
      // A seeded star label must not display a second ★ after moving the actual star.
      if (next.type === 'blank' && next.label === '★') delete next.label
      return next
    }
    return 'children' in node ? { ...node, children: map(node.children) } : node
  })
  return { ...prompt, blocks: map(prompt.blocks) }
}
export type AuthoringIssue = { field: string; message: string }
export function authoringIssues(group: BankGroupInput, types: readonly BankType[], topics?: readonly BankTopic[]): AuthoringIssue[] {
  const issues: AuthoringIssue[] = [], seen = new Set<string>()
  const add = (field: string, message: string) => issues.push({ field, message })
  if (group.is_active && !group.questions.length) add('shared', 'Thêm ít nhất một câu hỏi trước khi dùng cho đề mới.')
  const documents = [group.instructions, ...group.stimuli.map(s => s.content), ...group.questions.flatMap(q => [q.prompt, ...q.options.flatMap(o => o.presentation === 'content' ? [o.content] : [])])]
  // Match the canonical view: primary media may be in any prompt or shared stimulus,
  // including legacy groups with the common recording attached to the first question.
  const primaryNodes = [...group.stimuli.flatMap(s => documentNodes(s.content)), ...group.questions.flatMap(q => documentNodes(q.prompt))]
  for (const document of documents) for (const node of documentNodes(document)) if ('id' in node) {
    if (!node.id.trim() || seen.has(node.id)) add('shared', 'Có vị trí đánh dấu trùng hoặc chưa có mã. Kiểm tra nội dung được đánh dấu.')
    seen.add(node.id)
  }
  for (const [index, question] of group.questions.entries()) {
    const prefix = `q-${index}`, type = types.find(item => item.code === question.question_type)
    if (!Number.isSafeInteger(question.topic_id) || question.topic_id < 1) add(`${prefix}-topic`, `Câu ${index + 1}: hãy chọn chủ đề.`)
    if (question.options.length < (group.is_active ? 2 : 1)) add(`${prefix}-options`, `Câu ${index + 1}: ${group.is_active ? 'cần ít nhất hai lựa chọn' : 'thêm ít nhất một lựa chọn để lưu nháp'}.`)
    if (!question.options.some(option => option.position === question.correct_option_position)) add(`${prefix}-options`, `Câu ${index + 1}: hãy chọn đáp án đúng.`)
    if (topics && type && type.category !== topicCategory(topics.find(topic => topic.id === question.topic_id)?.name)) add(`${prefix}-topic`, `Câu ${index + 1}: dạng câu không thuộc chủ đề đã chọn. Hãy chọn lại chủ đề hoặc dạng câu.`)
    if (question.jlpt_level && (!type || !type.levels.includes(question.jlpt_level))) add(`${prefix}-type`, `Câu ${index + 1}: dạng bài không có ở trình độ này.`)
    if (group.is_active && !question.is_active) add(`${prefix}-prompt`, `Câu ${index + 1} đang tắt. Bật câu này hoặc tắt cả nhóm để lưu nháp.`)
    if (group.is_active && group.questions.some(other => other.jlpt_level !== question.jlpt_level || other.question_type !== question.question_type)) add(`${prefix}-type`, `Câu ${index + 1}: các câu trong nhóm cần cùng trình độ và dạng bài để ra đề.`)
    if (question.target_ref_id && !referenceChoices(group, question).some(ref => ref.value === question.target_ref_id)) add(`${prefix}-target`, `Câu ${index + 1}: vị trí được hỏi không còn tồn tại. Hãy chọn lại.`)
    if (group.is_active && type?.code === 'sentence_composition' && (!question.target_ref_id || compositionSlots(question.prompt).length !== 4 || documentNodes(question.prompt).filter(node => node.type === 'star').length !== 1)) add(`${prefix}-prompt`, `Câu ${index + 1}: cần bốn vị trí, trong đó có một dấu ★ được hỏi.`)
    if (group.is_active && type?.code === 'text_grammar' && !question.target_ref_id) add(`${prefix}-target`, `Câu ${index + 1}: hãy chọn ô trống trong đoạn văn.`)
    if (group.is_active && question.is_active) {
      if (type?.category === 'reading' && group.stimuli.length < (type.code === 'reading_integrated' ? 2 : 1)) add('shared', type.code === 'reading_integrated' ? 'Đọc tổng hợp cần ít nhất hai đoạn đọc.' : 'Hãy thêm đoạn đọc dùng chung.')
      if (type?.category === 'listening' && !primaryNodes.some(node => node.type === 'audio' && node.asset_version_id)) add('shared', 'Hãy chọn âm thanh cho bài nghe.')
      if (type?.code === 'listening_utterance' && !primaryNodes.some(node => node.type === 'image' && node.asset_version_id)) add('shared', 'Dạng nghe chọn lời nói cần có ảnh.')
    }
  }
  return issues
}
