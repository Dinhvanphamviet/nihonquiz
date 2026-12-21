import { bankData } from './useBank'
export async function loadBankTopics() {
  const items = []
  for (let offset=0;;) {
    const page=await bankData(window.desktop.listBankTopics({limit:100,offset}))
    items.push(...page.items)
    if(!page.has_more) return items
    if(!page.items.length) throw new Error('Chưa tải được chủ đề.')
    offset+=page.items.length
  }
}
