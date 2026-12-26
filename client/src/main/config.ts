/**
 * @file config.ts
 * @brief Đọc cấu hình TCP/TLS và kiểm tra chứng chỉ tin cậy của client.
 */
import { X509Certificate } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { isIP } from 'node:net'
import { dirname, resolve } from 'node:path'
import { parseEnv } from 'node:util'
import { RequestError } from './network/request-broker'
import type { ConnectionSettings } from '../shared/ipc'

export interface ConnectionConfig {
  host: string
  port: number
  ca: Buffer
  serverName: string
}

/**
 * @brief Kiểm tra giá trị là địa chỉ IP hoặc tên miền đúng định dạng.
 * @param value Host hoặc tên xác minh TLS cần kiểm tra.
 * @return true nếu là IP hợp lệ hoặc tên miền có các nhãn hợp lệ.
 */
function validHost(value: string): boolean {
  // Bước 1: Chấp nhận IP; nếu không phải IP thì kiểm tra độ dài và từng nhãn tên miền.
  return isIP(value) !== 0 || (value.length <= 253 && value.split('.').every(label =>
    /^[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?$/.test(label)))
}

const configKeys = ['NIHONQUIZ_HOST', 'NIHONQUIZ_PORT', 'NIHONQUIZ_CA_PATH', 'NIHONQUIZ_SERVER_NAME'] as const

/**
 * @brief Gộp cấu hình môi trường với tệp .env, ưu tiên biến môi trường.
 * @param env Biến môi trường dùng để đọc các khóa cấu hình kết nối.
 * @param envFilePath Đường dẫn tệp .env dùng làm cấu hình dự phòng.
 * @return Bốn khóa cấu hình kết nối sau khi áp dụng thứ tự ưu tiên.
 */
function readSettings(env: NodeJS.ProcessEnv, envFilePath: string): NodeJS.ProcessEnv {
  // Bước 1: Đọc và phân tích .env; bỏ qua tệp không tồn tại, báo lỗi đọc khác.
  let fileSettings: NodeJS.ProcessEnv = {}
  try { fileSettings = parseEnv(readFileSync(envFilePath, 'utf8')) } catch (error) {
    // Chỉ chấp nhận thiếu tệp .env. Lỗi đọc khác phải được báo để tránh âm thầm dùng cấu hình sai.
    if ((error as NodeJS.ErrnoException).code !== 'ENOENT') {
      throw new RequestError('CONFIGURATION_ERROR', 'Cannot read the connection configuration file')
    }
  }
  // Bước 2: Chỉ lấy các khóa kết nối cho phép, ưu tiên env rồi mới đến .env.
  const settings: NodeJS.ProcessEnv = {}
  for (const key of configKeys) settings[key] = env[key] ?? fileSettings[key]
  // Bước 3: Trả cấu hình đã gộp để bước sau kiểm tra giá trị.
  return settings
}

/**
 * @brief Dựng cấu hình kết nối và nạp chứng chỉ CA từ tệp.
 * @param env Biến môi trường dùng để đọc các khóa cấu hình kết nối.
 * @param envFilePath Đường dẫn tệp .env dùng làm cấu hình dự phòng.
 * @param endpoint Host/port đã lưu từ giao diện, nếu có; được ưu tiên hơn env.
 * @return Cấu hình TCP/TLS; null nếu chưa cấu hình; ném RequestError khi cấu hình hoặc CA không hợp lệ.
 */
export function loadConnectionConfig(
  env: NodeJS.ProcessEnv = process.env,
  envFilePath = resolve(process.cwd(), '.env'),
  endpoint?: ConnectionSettings,
): ConnectionConfig | null {
  // Bước 1: Đọc cấu hình, trả null khi chưa có endpoint hoặc bất kỳ khóa kết nối nào.
  const settings = readSettings(env, envFilePath)
  if (!endpoint && configKeys.every(key => settings[key] === undefined)) return null
  // Bước 2: Ưu tiên host/port đã lưu trên UI; lấy tên TLS và đường dẫn CA từ cấu hình.
  const host = endpoint?.host ?? settings.NIHONQUIZ_HOST ?? 'localhost'
  const portText = endpoint ? String(endpoint.port) : settings.NIHONQUIZ_PORT ?? '8443'
  const serverName = settings.NIHONQUIZ_SERVER_NAME ?? host
  const caPath = settings.NIHONQUIZ_CA_PATH
  const port = Number(portText)
  // Bước 3: Kiểm tra host, tên TLS, cổng 1–65535 và đường dẫn CA.
  if (!validHost(host) || !validHost(serverName) || !/^\d+$/.test(portText)
    || !Number.isInteger(port) || port < 1 || port > 65535 || !caPath?.trim()) {
    throw new RequestError('CONFIGURATION_ERROR', 'Configure a valid host, port and CA certificate path')
  }
  try {
    // Bước 4: Đọc PEM, kiểm tra các khối chứng chỉ rồi trả cấu hình; chuẩn hóa lỗi đọc CA.
    const ca = readFileSync(resolve(dirname(envFilePath), caPath))
    const certificates = ca.toString('utf8').match(/-----BEGIN CERTIFICATE-----[\s\S]*?-----END CERTIFICATE-----/g)
    if (!certificates?.length) throw new Error()
    for (const certificate of certificates) new X509Certificate(certificate)
    return { host, port, ca, serverName }
  } catch {
    // Gom lỗi đọc tệp và lỗi chứng chỉ thành lỗi cấu hình, không hạ mức kiểm tra TLS.
    throw new RequestError('CONFIGURATION_ERROR', 'Cannot load the configured CA certificates')
  }
}
