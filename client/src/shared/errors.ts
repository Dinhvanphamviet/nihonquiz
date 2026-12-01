/* Mã lỗi V1 ổn định; vẫn phải hiển thị an toàn mã chưa biết từ phiên bản sau. */
export const ERROR_CODES = [
  "UNSUPPORTED_VERSION",
  "HANDSHAKE_REQUIRED",
  "INVALID_STATE",
  "UNKNOWN_ACTION",
  "INVALID_ENVELOPE",
  "INVALID_PAYLOAD",
  "AUTH_REQUIRED",
  "ALREADY_AUTHENTICATED",
  "USERNAME_TAKEN",
  "INVALID_CREDENTIALS",
  "INVALID_SESSION",
  "FORBIDDEN",
  "ROOM_NOT_FOUND",
  "ROOM_NOT_WAITING",
  "ROOM_NOT_STARTED",
  "RESULTS_NOT_READY",
  "EXAM_NOT_FOUND",
  "EXAM_NOT_STARTED",
  "EXAM_EXPIRED",
  "EXAM_CLOSED",
  "ATTEMPT_SUBMITTED",
  "SECTION_NOT_ACTIVE",
  "QUESTION_NOT_FOUND",
  "INVALID_OPTION",
  "ANSWERS_CHANGED",
  "ASSET_NOT_FOUND",
  "INSUFFICIENT_QUESTIONS",
  "PAYLOAD_TOO_LARGE",
  "SERVER_BUSY",
  "INTERNAL_ERROR"
] as const

export type KnownErrorCode = typeof ERROR_CODES[number]
export type ErrorCode = KnownErrorCode | (string & {})
export type JsonValue = null | boolean | number | string | JsonValue[] | { [key: string]: JsonValue }
export interface AppError { code: ErrorCode; message: string; details: { [key: string]: JsonValue } }
