import type { BankFilter } from '@shared/models'

/** Hidden difficulty fields must never affect a request or reappear with an old value. */
export function updateBankFilter(previous: BankFilter, patch: Partial<BankFilter> = {}): BankFilter {
  const next = { ...previous, ...patch }
  for (const key of Object.keys(next) as (keyof BankFilter)[])
    if (next[key] === undefined) delete next[key]
  if (next.entry_kind === 'single') delete next.group_difficulty
  if (next.entry_kind === 'group') delete next.question_difficulty
  return next
}
