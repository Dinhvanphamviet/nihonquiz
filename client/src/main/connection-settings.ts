/**
 * @file connection-settings.ts
 * @brief Đọc và ghi địa chỉ server mà người dùng chọn trong giao diện.
 */
import { randomUUID } from 'node:crypto'
import { mkdirSync, readFileSync, renameSync, statSync, unlinkSync, writeFileSync } from 'node:fs'
import { dirname } from 'node:path'
import type { ConnectionSettings } from '../shared/ipc'
import { normalizeConnectionSettings } from '../shared/validation'
import { loadConnectionConfig } from './config'
import { RequestError } from './network/request-broker'

export class ConnectionSettingsStore {
  /**
   * @brief Ghi nhận vị trí tệp cài đặt, .env và biến môi trường.
   * @param file Tệp JSON lưu host/port người dùng chọn.
   * @param envFile Đường dẫn .env dùng khi dựng cấu hình TLS.
   * @param env Biến môi trường dùng để đọc các khóa cấu hình kết nối.
   */
  constructor(private readonly file: string, private readonly envFile: string,
    private readonly env: NodeJS.ProcessEnv = process.env) {
    // Bước 1: Ghi nhận các tham số thành thuộc tính qua parameter properties; chưa thực hiện I/O.
  }

  /**
   * @brief Đọc endpoint đã lưu để hiển thị trong hộp thoại kết nối.
   * @return Host/port đã chuẩn hóa hoặc null nếu chưa lưu.
   */
  get(): ConnectionSettings | null {
    // Bước 1: Đọc tệp endpoint và đổi trường hợp chưa có tệp thành null.
    return this.readSaved() ?? null
  }

  /**
   * @brief Ghép endpoint đã lưu với cấu hình TLS.
   * @return Cấu hình kết nối hoặc null; có thể ném lỗi cấu hình.
   */
  loadConfig() {
    // Bước 1: Đọc endpoint đã lưu rồi chuyển cùng env và .env sang bộ nạp cấu hình.
    return loadConnectionConfig(this.env, this.envFile, this.readSaved())
  }

  /**
   * @brief Kiểm tra và ghi endpoint bằng tệp tạm rồi đổi tên.
   * @param input Dữ liệu đầu vào theo hợp đồng API của thao tác.
   */
  save(input: ConnectionSettings): void {
    // Bước 1: Chuẩn hóa host/port, từ chối dữ liệu không hợp lệ.
    const result = normalizeConnectionSettings(input)
    // Kiểm tra lại endpoint trước khi tạo thư mục hoặc đụng tới tệp cấu hình đang dùng.
    if (!result.ok) throw new RequestError('INVALID_PAYLOAD', 'Invalid endpoint')
    // Bước 2: Tạo thư mục cha và tên tệp tạm riêng cho lượt lưu.
    mkdirSync(dirname(this.file), { recursive: true })
    const temporary = `${this.file}.${randomUUID()}.tmp`
    try {
      // Bước 3: Ghi JSON vào tệp mới rồi đổi tên sang tệp cài đặt chính.
      writeFileSync(temporary, JSON.stringify(result.value), { encoding: 'utf8', flag: 'wx', mode: 0o600 })
      renameSync(temporary, this.file)
    } finally {
      // Bước 4: Dọn tệp tạm còn lại dù thao tác ghi/đổi tên thành công hay lỗi.
      try { unlinkSync(temporary) } catch { /* Renamed or never created. */ }
    }
  }

  /**
   * @brief Đọc endpoint đã lưu với giới hạn kích thước và kiểm tra dữ liệu.
   * @return Endpoint hợp lệ hoặc undefined nếu chưa có tệp; ném lỗi với tệp hỏng.
   */
  private readSaved(): ConnectionSettings | undefined {
    // Bước 1: Đọc tệp tối đa 4096 byte; phân biệt chưa có tệp với lỗi đọc.
    let text: string
    try {
      // Từ chối tệp cài đặt lớn bất thường trước khi đọc toàn bộ vào bộ nhớ.
      if (statSync(this.file).size > 4096) throw new Error('Invalid settings size')
      text = readFileSync(this.file, 'utf8')
    } catch (error) {
      // Chưa có tệp thì dùng cấu hình mặc định. Các lỗi đọc khác cần được thông báo.
      if ((error as NodeJS.ErrnoException).code === 'ENOENT') return undefined
      throw new RequestError('CONFIGURATION_ERROR', 'Cannot read connection settings')
    }
    try {
      // Bước 2: Phân tích JSON và chuẩn hóa endpoint trước khi trả cho bên gọi.
      const result = normalizeConnectionSettings(JSON.parse(text))
      if (!result.ok) throw new Error('Invalid settings')
      return result.value
    } catch { throw new RequestError('CONFIGURATION_ERROR', 'Invalid stored connection settings') } // Không sử dụng địa chỉ lấy từ JSON bị hỏng hoặc không vượt qua bước kiểm tra cấu hình.
  }
}
