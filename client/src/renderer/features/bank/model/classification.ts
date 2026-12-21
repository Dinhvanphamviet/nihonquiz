import type { BankGroupDetail, BankGroupInput, BankGroupSummary, BankType, Page } from '@shared/models'

export type BankEntryKind = 'single' | 'group' | 'unknown'
export type ClassifiedBankEntry = BankGroupSummary & { entryKind: BankEntryKind }

/** Catalog selection_unit is authoritative for typed questions, including singleton groups. */
export function classifyBankEntry(group: Pick<BankGroupInput, 'questions' | 'stimuli'>, types: readonly BankType[]): BankEntryKind {
  if (group.questions.length !== 1) return 'group'
  const question = group.questions[0]
  if (question.question_type === null && question.jlpt_level === null)
    return group.stimuli.length ? 'group' : 'single'
  const type = types.find(type => type.code === question.question_type)
  if (!type || !question.jlpt_level || !type.levels.includes(question.jlpt_level)) return 'unknown'
  return type.selection_unit === 'group' ? 'group' : 'single'
}

export const bankEntryLabel = (id: number, kind: BankEntryKind) => `${kind === 'single' ? 'Câu đơn' : kind === 'group' ? 'Nhóm' : 'Nội dung'} #${id}`

/** Enrich only this page using existing detail APIs. No global cache or client-side filtering. */
export async function classifyBankPage(
  page: Page<BankGroupSummary>, types: readonly BankType[],
  read: (id: number) => Promise<BankGroupDetail>, signal: AbortSignal,
  entryKind?: 'single' | 'group',
): Promise<Page<ClassifiedBankEntry> & { types: readonly BankType[] }> {
  if (signal.aborted) throw new Error('Bank page read cancelled')
  // BANK_LIST_GROUPS applies entry_kind on the server before pagination.
  // Its filtered results already have a known kind; avoid an N+1 detail round trip.
  if (entryKind) return { ...page, items: page.items.map(item => ({ ...item, entryKind })), types }
  const items = page.items.map(item => ({ ...item, entryKind: (item.question_count === 1 ? 'unknown' : 'group') as BankEntryKind }))
  let next = 0, stopped = false
  const worker = async () => {
    while (!signal.aborted && !stopped) {
      const index = next++
      if (index >= items.length) return
      const item = items[index]
      if (item.question_count !== 1) continue
      try {
        const detail = await read(item.id)
        if (!signal.aborted && detail.id === item.id && detail.questions.length === item.question_count)
          item.entryKind = classifyBankEntry(detail, types)
      } catch (error) {
        // A readable summary can have an oversized detail, or disappear between requests.
        const code = error && typeof error === 'object' && 'code' in error ? error.code : null
        if (code !== 'PAYLOAD_TOO_LARGE' && code !== 'QUESTION_NOT_FOUND') { stopped = true; throw error }
      }
    }
  }
  await Promise.all(Array.from({ length: Math.min(3, items.length) }, worker))
  if (signal.aborted) throw new Error('Bank page read cancelled')
  return { ...page, items, types }
}
