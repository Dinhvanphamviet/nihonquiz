import type { ContentDocument, ContentNode } from '@shared/models'

export type MediaNode = Extract<ContentNode, { type: 'image' | 'audio' }>
export type MediaLocation = { path: number[]; node: MediaNode }
export function documentMedia(document: ContentDocument): MediaLocation[] {
  const result: MediaLocation[] = [], pending = document.blocks.map((node, index) => ({ node, path: [index] })).reverse()
  while (pending.length) {
    const item = pending.pop()!
    if (item.node.type === 'image' || item.node.type === 'audio') result.push({ path: item.path, node: item.node })
    if ('children' in item.node) pending.push(...item.node.children.map((node, index) => ({ node, path: [...item.path, index] })).reverse())
  }
  return result
}
/** Sửa một tệp đính kèm lồng nhau, giữ nguyên các nút xung quanh, ID, thứ tự và metadata. */
export function updateDocumentMedia(document: ContentDocument, path: readonly number[], replacement: MediaNode | null): ContentDocument {
  if (!path.length) return document
  function update(nodes: ContentNode[], depth: number): ContentNode[] {
    const index = path[depth], node = nodes[index]
    if (!node) return nodes
    if (depth === path.length - 1) {
      if (node.type !== 'image' && node.type !== 'audio') return nodes
      return replacement ? nodes.map((old, i) => i === index ? replacement : old) : nodes.filter((_, i) => i !== index)
    }
    if (!('children' in node)) return nodes
    const children = update(node.children, depth + 1)
    return children === node.children ? nodes : nodes.map((old, i) => i === index ? { ...node, children } : old)
  }
  const blocks = update(document.blocks, 0)
  return blocks === document.blocks ? document : { ...document, blocks }
}
export function appendDocumentMedia(document: ContentDocument, kind: 'image' | 'audio', id: string): ContentDocument {
  return { ...document, blocks: [...document.blocks, { type: kind, asset_version_id: id }] }
}
