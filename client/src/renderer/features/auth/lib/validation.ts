import { registrationPasswordIssue } from '@shared/passwordPolicy'

const encoder = new TextEncoder()
const validText = (value: string) => !value.includes('\0') && new TextDecoder('utf-8', { ignoreBOM: true }).decode(encoder.encode(value)) === value
type Fields = 'username' | 'password' | 'displayName' | 'confirmPassword'
export type FieldErrors = Partial<Record<Fields, string>>

function usernameError(value: string): string | undefined {
  if (!value.trim()) return 'Vui lòng nhập tên đăng nhập.'
  return /^[A-Za-z0-9_-]{3,32}$/.test(value) ? undefined
    : 'Tên đăng nhập phải có 3–32 ký tự, chỉ dùng chữ cái tiếng Anh, số, _ hoặc -.'
}
function passwordError(value: string): string | undefined {
  if (!value) return 'Vui lòng nhập mật khẩu.'
  if (!validText(value)) return 'Mật khẩu chứa ký tự không được hỗ trợ. Vui lòng nhập lại.'
  const length = encoder.encode(value).length
  if (length < 8) return 'Mật khẩu quá ngắn. Vui lòng nhập mật khẩu dài hơn.'
  if (length > 128) return 'Mật khẩu quá dài. Vui lòng dùng mật khẩu ngắn hơn.'
  return undefined
}
export function displayNameError(value: string): string | undefined {
  if (!value.trim()) return 'Vui lòng nhập tên hiển thị.'
  if (!validText(value)) return 'Tên hiển thị chứa ký tự không được hỗ trợ. Vui lòng nhập lại.'
  const length = encoder.encode(value.trim()).length
  return length <= 200 ? undefined : 'Tên hiển thị quá dài. Vui lòng rút gọn.'
}
export function validateSignIn(values: { username: string; password: string }): FieldErrors {
  const errors: FieldErrors = {}
  const username = usernameError(values.username), password = passwordError(values.password)
  if (username) errors.username = username
  if (password) errors.password = password
  return errors
}
export function validateSignUp(values: { username: string; password: string; displayName: string; confirmPassword: string }): FieldErrors {
  const errors: FieldErrors = {}
  const username = usernameError(values.username)
  if (username) errors.username = username
  if (!values.password) errors.password = 'Vui lòng nhập mật khẩu.'
  else {
    const issue = registrationPasswordIssue(values.password)
    if (issue) errors.password = {
      invalid: 'Mật khẩu chứa ký tự không được hỗ trợ. Vui lòng nhập lại.',
      tooLong: 'Mật khẩu quá dài. Vui lòng dùng mật khẩu ngắn hơn.',
      tooShort: 'Mật khẩu phải có ít nhất 9 ký tự.',
      missingNumber: 'Mật khẩu phải có ít nhất một chữ số (0–9).',
      missingSpecial: 'Mật khẩu phải có ký tự đặc biệt, ví dụ !, @, #.',
    }[issue]
  }
  const name = displayNameError(values.displayName)
  if (name) errors.displayName = name
  if (!values.confirmPassword) errors.confirmPassword = 'Vui lòng nhập lại mật khẩu.'
  else if (values.password !== values.confirmPassword) errors.confirmPassword = 'Mật khẩu nhập lại không khớp.'
  return errors
}
