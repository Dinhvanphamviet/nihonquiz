import type { Page } from '@shared/models'
export async function allPages<T>(load: (offset: number) => Promise<Page<T>>, alive: () => boolean): Promise<T[]> {
  const items: T[] = []
  for (let offset = 0; alive();) {
    const page = await load(offset)
    if (!alive()) return []
    items.push(...page.items)
    if (!page.has_more) return items
    if (page.offset !== offset || page.items.length === 0) throw new Error('Danh mục đã thay đổi. Vui lòng tải lại.')
    offset = page.offset + page.items.length
  }
  return []
}
