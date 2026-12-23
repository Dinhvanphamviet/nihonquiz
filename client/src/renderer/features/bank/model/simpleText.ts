import type { BankQuestionInput, ContentDocument, ContentNode } from '@shared/models'

type SimpleNode = Exclude<ContentNode, { children: ContentNode[] } | { type: 'image' | 'audio' }>
const simple = (node: ContentNode): node is SimpleNode => ['text', 'marked_text', 'ruby', 'blank', 'star', 'line_break'].includes(node.type)
const valueOf = (node: SimpleNode) => node.type === 'ruby' ? node.base : node.type === 'blank' ? '（　）' : node.type === 'star' ? '★' : node.type === 'line_break' ? '\n' : 'text' in node ? node.text : ''
function compact(nodes: SimpleNode[]): SimpleNode[] {
  const result: SimpleNode[] = []
  for (const node of nodes) {
    const last = result.at(-1)
    if (last?.type === 'text' && node.type === 'text' && Object.keys(last).length === 2 && Object.keys(node).length === 2) result[result.length - 1] = { type: 'text', text: last.text + node.text }
    else result.push(node)
  }
  return result.length ? result : [{ type: 'text', text: '' }]
}
/** Chỉ chỉnh cấu trúc có thể lưu và mở lại mà vẫn giữ nguyên định dạng tài liệu. */
export function simpleText(document: ContentDocument) {
  const container = document.blocks.length === 1 && document.blocks[0].type === 'paragraph' ? document.blocks[0] : null
  const nodes = container ? container.children : document.blocks
  if (!nodes.every(simple)) return null
  if (nodes.some(node => (node.type === 'marked_text' || node.type === 'ruby') && !valueOf(node))) return null
  let offset = 0
  const spans = nodes.map(node => { const start = offset; offset += valueOf(node).length; return { node, start, end: offset } })
  return { text: nodes.map(valueOf).join(''), spans,
    wrap: (next: SimpleNode[]): ContentDocument => ({ ...document, blocks: container ? [{ ...container, children: compact(next) }] : compact(next) }) }
}
function fragment(node: SimpleNode, start: number, end: number): SimpleNode {
  const text = valueOf(node).slice(start, end)
  if (node.type === 'text' || node.type === 'marked_text') return { ...node, text }
  if (node.type === 'ruby') return { ...node, base: text }
  return node
}
function slice(projected: NonNullable<ReturnType<typeof simpleText>>, start: number, end: number): SimpleNode[] {
  return projected.spans.flatMap(span => {
    const left = Math.max(start, span.start), right = Math.min(end, span.end)
    return left < right ? [left === span.start && right === span.end ? span.node : fragment(span.node, left - span.start, right - span.start)] : []
  })
}
function plainNodes(text: string): SimpleNode[] {
  return text.split('\n').flatMap((line, index) => [...(index ? [{ type: 'line_break' as const }] : []), ...(line ? [{ type: 'text' as const, text: line }] : [])])
}
/** Áp dụng phần sửa văn bản nhưng giữ ID tham chiếu, cách đọc ruby và cấu trúc đoạn. */
export function editSimpleText(document: ContentDocument, next: string): ContentDocument | null {
  const projected = simpleText(document)
  if (!projected) return null
  const before = projected.text
  if (before === next) return document
  let start = 0, end = before.length, nextEnd = next.length
  while (start < end && start < nextEnd && before[start] === next[start]) start++
  while (end > start && nextEnd > start && before[end - 1] === next[nextEnd - 1]) { end--; nextEnd-- }
  const inserted = next.slice(start, nextEnd)
  const containing = projected.spans.find(span => (span.node.type === 'marked_text' || span.node.type === 'ruby') && start >= span.start && end <= span.end && (end > start || start > span.start && start < span.end))
  if (containing) {
    const node = containing.node, text = valueOf(node).slice(0, start - containing.start) + inserted + valueOf(node).slice(end - containing.start)
    const replacement: SimpleNode[] = !text ? [] : node.type === 'ruby' ? [{ ...node, base: text }] : node.type === 'marked_text' ? [{ ...node, text }] : []
    return projected.wrap([...slice(projected, 0, containing.start), ...replacement, ...slice(projected, containing.end, before.length)])
  }
  // Ô trống hoặc dấu sao là một phần tử nguyên vẹn, kể cả khi thao tác sửa chạm vào một phần nhãn.
  for (const span of projected.spans) if ((span.node.type === 'blank' || span.node.type === 'star') && (start < span.end && end > span.start || start === end && start > span.start && start < span.end)) {
    start = Math.min(start, span.start); end = Math.max(end, span.end)
  }
  return projected.wrap([...slice(projected, 0, start), ...plainNodes(inserted), ...slice(projected, end, before.length)])
}
function boundary(text: string, offset: number) {
  return Number.isInteger(offset) && offset >= 0 && offset <= text.length && !(offset > 0 && /[\uD800-\uDBFF]/.test(text[offset - 1]) && /[\uDC00-\uDFFF]/.test(text[offset] ?? ''))
}
export function annotateSimpleText(document: ContentDocument, start: number, end: number, kind: 'marked_text' | 'blank', id: string): ContentDocument | null {
  const projected = simpleText(document)
  if (!projected || !boundary(projected.text, start) || !boundary(projected.text, end) || start > end || !id || projected.spans.some(span => 'id' in span.node && span.node.id === id)) return null
  const selected = projected.text.slice(start, end)
  if (kind === 'marked_text' && !selected.trim()) return null
  if (projected.spans.some(span => span.node.type !== 'text' && (start < span.end && end > span.start || start === end && start > span.start && start < span.end))) return null
  const node: SimpleNode = kind === 'marked_text' ? { type: kind, id, text: selected, underline: true } : { type: kind, id }
  return projected.wrap([...slice(projected, 0, start), node, ...slice(projected, end, projected.text.length)])
}
export function removeSimpleAnnotation(document: ContentDocument, id: string): ContentDocument | null {
  const projected = simpleText(document)
  return projected ? projected.wrap(projected.spans.flatMap(({ node }) => 'id' in node && node.id === id ? node.type === 'marked_text' ? [{ type: 'text' as const, text: node.text }] : [] : [node])) : null
}

/** Chỉ thêm trường còn thiếu. Giữ nguyên đáp án và cách biểu diễn phương án đọc bằng lời. */
export function prepareTextQuestion(question: BankQuestionInput, expected?: number): BankQuestionInput {
  if (!expected || question.options.length >= expected || !question.options.every(option => option.presentation === 'content')) return question
  return { ...question, options: [...question.options, ...Array.from({ length: expected - question.options.length }, (_, index) => ({ position: question.options.length + index + 1, presentation: 'content' as const, content: { blocks: [{ type: 'text' as const, text: '' }] } }))] }
}
export function hasDocumentContent(document: ContentDocument): boolean {
  return document.blocks.some(node => 'children' in node ? hasDocumentContent({ blocks: node.children }) : node.type === 'image' || node.type === 'audio' ? !!node.asset_version_id : node.type === 'ruby' ? !!node.base.trim() : 'text' in node ? !!node.text.trim() : false)
}

export function ordinaryTextIssues(question: BankQuestionInput, index: number, expected: number | undefined, active: boolean): { field: string; message: string }[] {
  if (!active) return []
  const issues: { field: string; message: string }[] = [], prefix = `q-${index}`
  if (!hasDocumentContent(question.prompt)) issues.push({ field: `${prefix}-prompt`, message: `Câu ${index + 1}: hãy nhập nội dung câu hỏi.` })
  return [...issues, ...contentOptionIssues(question, index, expected, active)]
}

export function contentOptionIssues(question: BankQuestionInput, index: number, expected: number | undefined, active: boolean, label: 'answer' | 'fragment' = 'answer'): { field: string; message: string }[] {
  if (!active) return []
  const issues: { field: string; message: string }[] = [], prefix = `q-${index}`
  if (expected && (question.options.length !== expected || question.options.some(answer => answer.presentation !== 'content'))) issues.push({ field: `${prefix}-options`, message: `Dạng này cần ${expected} ${label === 'fragment' ? 'lựa chọn' : 'phương án'} có nội dung.` })
  question.options.forEach((answer, i) => { if (answer.presentation === 'content' && !hasDocumentContent(answer.content)) issues.push({ field: `${prefix}-option-${i}`, message: label === 'fragment' ? `Hãy nhập lựa chọn ${i + 1}.` : `Hãy nhập phương án ${i < 26 ? String.fromCharCode(65 + i) : i + 1}.` }) })
  return issues
}
