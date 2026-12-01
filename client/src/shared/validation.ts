/* Helper T01; kiểm tra JSON/response đầy đủ thuộc task codec T03. */
export type ValidationResult<T> = { ok: true; value: T } | { ok: false; code: 'INVALID_PAYLOAD' }

export function isSafeInteger(value: unknown, min = 0, max = Number.MAX_SAFE_INTEGER): value is number {
  return typeof value === 'number' && Number.isSafeInteger(value)
    && Number.isSafeInteger(min) && Number.isSafeInteger(max) && min <= max
    && min >= -Number.MAX_SAFE_INTEGER && max <= Number.MAX_SAFE_INTEGER
    && value >= min && value <= max
}

/* Chỉ undefined (trường không có) dùng mặc định; null, 0 và false không dùng mặc định. */
export function normalizePagination(input: { limit?: unknown; offset?: unknown }): ValidationResult<{ limit: number; offset: number }> {
  const limit = input.limit === undefined ? 20 : input.limit
  const offset = input.offset === undefined ? 0 : input.offset
  return isSafeInteger(limit, 1, 100) && isSafeInteger(offset)
    ? { ok: true, value: { limit, offset } } : { ok: false, code: 'INVALID_PAYLOAD' }
}

export function normalizeCursorPage(input: { cursor?: unknown; limit?: unknown }, defaultLimit: number, maximumLimit: number): ValidationResult<{ cursor: number; limit: number }> {
  const cursor = input.cursor === undefined ? 0 : input.cursor
  const limit = input.limit === undefined ? defaultLimit : input.limit
  return isSafeInteger(maximumLimit, 1) && isSafeInteger(defaultLimit, 1, maximumLimit)
    && isSafeInteger(cursor) && isSafeInteger(limit, 1, maximumLimit)
    ? { ok: true, value: { cursor, limit } } : { ok: false, code: 'INVALID_PAYLOAD' }
}
