import type { BankFilter } from '@shared/models'

/** Bỏ bộ lọc đã đặt lại, giữ null cho lựa chọn chưa gắn thông tin. */
export function updateBankFilter(previous: BankFilter, patch: Partial<BankFilter> = {}): BankFilter {
  const next = { ...previous, ...patch }
  for (const key of Object.keys(next) as (keyof BankFilter)[])
    if (next[key] === undefined) delete next[key]
  return next
}
