/* Helper T01; kiểm tra JSON/response đầy đủ thuộc task codec T03. */
import type { ConnectionSettings } from './ipc'
export type ValidationResult<T> = { ok: true; value: T } | { ok: false; code: 'INVALID_PAYLOAD' }

export function isValidConnectionHost(host: string): boolean {
  if (!host || host.length > 253) return false
  if (host.includes(':')) {
    try { return new URL(`http://[${host}]/`).hostname.startsWith('[') } catch { return false }
  }
  if (/^[0-9.]+$/.test(host)) {
    return host.split('.').length === 4 && host.split('.').every(part => /^(0|[1-9][0-9]{0,2})$/.test(part) && Number(part) <= 255)
  }
  return host.split('.').every(label => /^[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?$/.test(label))
}

export function normalizeConnectionSettings(input: unknown): ValidationResult<ConnectionSettings> {
  if (!input || typeof input !== 'object' || Array.isArray(input)) return { ok: false, code: 'INVALID_PAYLOAD' }
  const value = input as Record<string, unknown>
  if (Object.keys(value).length !== 2 || typeof value.host !== 'string'
    || !isValidConnectionHost(value.host.trim()) || !isSafeInteger(value.port, 1, 65535)) {
    return { ok: false, code: 'INVALID_PAYLOAD' }
  }
  return { ok: true, value: { host: value.host.trim(), port: value.port } }
}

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
