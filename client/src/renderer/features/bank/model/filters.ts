import type { BankFilter } from '@shared/models'

/** Trường độ khó bị ẩn không được đi vào yêu cầu. Khi mở lại, không dùng giá trị cũ. */
export function updateBankFilter(previous: BankFilter, patch: Partial<BankFilter> = {}): BankFilter {
  const next = { ...previous, ...patch }
  for (const key of Object.keys(next) as (keyof BankFilter)[])
    if (next[key] === undefined) delete next[key]
  if (next.entry_kind === 'single') delete next.group_difficulty
  if (next.entry_kind === 'group') delete next.question_difficulty
  return next
}
