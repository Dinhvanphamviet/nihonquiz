/** Chính sách chỉ dành cho mật khẩu đăng ký; không thay đổi đăng nhập tài khoản cũ. */
export const REGISTRATION_PASSWORD_HINT = 'Ít nhất 9 ký tự, có số và ký tự đặc biệt (ví dụ !, @, #).'
export type RegistrationPasswordIssue = 'invalid' | 'tooLong' | 'tooShort' | 'missingNumber' | 'missingSpecial'

export function registrationPasswordIssue(value: string): RegistrationPasswordIssue | undefined {
  const bytes = new TextEncoder().encode(value)
  if (value.includes('\0') || new TextDecoder('utf-8', { ignoreBOM: true }).decode(bytes) !== value) return 'invalid'
  if (bytes.length > 128) return 'tooLong'
  if (Array.from(value).length < 9) return 'tooShort'
  if (!/[0-9]/.test(value)) return 'missingNumber'
  // Dấu câu/ký hiệu ASCII; chữ Unicode và khoảng trắng không tính là ký tự đặc biệt.
  if (!/[\x21-\x2f\x3a-\x40\x5b-\x60\x7b-\x7e]/.test(value)) return 'missingSpecial'
  return undefined
}

export function isRegistrationPassword(value: unknown): boolean {
  return typeof value === 'string' && registrationPasswordIssue(value) === undefined
}
