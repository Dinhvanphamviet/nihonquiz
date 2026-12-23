import type { BankQuestionInput, ContentDocument, ContentNode } from '@shared/models'
import { addCompositionSlots, compositionSlots, documentNodes } from './authoring'
import { prepareTextQuestion } from './simpleText'

/** Chỉ thêm phần còn thiếu. Giữ nguyên ô cũ sai định dạng và các phương án dư. */
export function prepareCompositionQuestion(question: BankQuestionInput, makeIds: () => readonly string[], expected = 4): BankQuestionInput {
  const next = prepareTextQuestion(question, expected)
  if (documentNodes(next.prompt).some(node => node.type === 'blank' || node.type === 'star')) return next
  const ids = makeIds()
  return { ...next, prompt: addCompositionSlots(next.prompt, ids), target_ref_id: ids[2] }
}

/** Chỉ tách bố cục khi có thể ghép lại các phần trước và sau mà vẫn đủ cấu trúc. */
export function compositionParts(prompt: ContentDocument) {
  const slots = compositionSlots(prompt)
  if (slots.length !== 4) return null
  function split(nodes: ContentNode[], wrap: (before: ContentNode[], after: ContentNode[]) => ContentDocument) {
    const first = nodes.indexOf(slots[0])
    if (first < 0 || !slots.every((slot, i) => nodes[first + i] === slot)) return null
    return { before: { blocks: nodes.slice(0, first) }, after: { blocks: nodes.slice(first + 4) },
      update: (before: ContentDocument, after: ContentDocument) => wrap(before.blocks, after.blocks) }
  }
  const root = split(prompt.blocks, (before, after) => ({ ...prompt, blocks: [...before, ...slots, ...after] }))
  if (root) return root
  for (const [index, block] of prompt.blocks.entries()) {
    if (block.type !== 'paragraph') continue
    // Trình soạn cũ thêm sau phần mở đầu một đoạn chỉ chứa các ô.
    if (block.children.length === 4 && slots.every((slot, i) => block.children[i] === slot)) return {
      before: { blocks: prompt.blocks.slice(0, index) }, after: { blocks: prompt.blocks.slice(index + 1) },
      update: (before: ContentDocument, after: ContentDocument): ContentDocument => ({ ...prompt, blocks: [...before.blocks, block, ...after.blocks] }),
    }
    if (prompt.blocks.length === 1) return split(block.children, (before, after) => ({ ...prompt, blocks: [{ ...block, children: [...before, ...slots, ...after] }] }))
  }
  return null
}

/** Chuẩn hóa cấu trúc lúc lưu. Việc cấp ID giữ nguyên các ô đã có trên trình soạn. */
export const newCompositionIds = () => Array.from({ length: 4 }, () => `ref-${crypto.randomUUID()}`)
