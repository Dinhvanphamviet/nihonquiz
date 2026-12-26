/**
 * @file session-store.ts
 * @brief Lưu thông tin khôi phục phiên theo server bằng bộ nhớ và kho mã hóa hệ điều hành.
 */
import { createHash, randomUUID } from 'node:crypto'
import { mkdirSync, readFileSync, renameSync, statSync, unlinkSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import type { ConnectionConfig } from '../config'
import type { SessionCredentials } from '../../shared/models'

export interface TokenEncryption {
  isAsyncEncryptionAvailable(): Promise<boolean>
  getSelectedStorageBackend(): string
  encryptStringAsync(value: string): Promise<Buffer>
  decryptStringAsync(value: Buffer): Promise<{ result: string; shouldReEncrypt: boolean }>
}

/**
 * @brief Tạo khóa phân vùng kho phiên theo endpoint và chứng chỉ tin cậy.
 * @param config Cấu hình host, port, tên xác minh TLS và CA tin cậy.
 * @return Chuỗi SHA-256 của host, port, tên TLS và dấu vân tay CA.
 */
export function serverIdentity(config: ConnectionConfig): string {
  // Bước 1: Chuẩn hóa tên host/TLS và băm các thành phần để tránh dùng token nhầm server.
  return createHash('sha256').update(JSON.stringify([
    config.host.toLowerCase(), config.port, config.serverName.toLowerCase(),
    createHash('sha256').update(config.ca).digest('hex'),
  ])).digest('hex')
}

/**
 * @brief Kiểm tra cấu trúc token khôi phục và thời điểm hết hạn.
 * @param value Giá trị đầu vào cần kiểm tra.
 * @return true nếu token hex 64 ký tự và hạn dùng là số nguyên an toàn dương; không tự xác nhận token còn hạn.
 */
function credentialsValid(value: unknown): value is SessionCredentials {
  // Bước 1: Loại null hoặc dữ liệu không phải đối tượng.
  if (!value || typeof value !== 'object') return false
  // Bước 2: Kiểm tra định dạng resume_token và kiểu/miền expires_at.
  const item = value as SessionCredentials
  return typeof item.resume_token === 'string' && /^[0-9a-f]{64}$/.test(item.resume_token)
    && Number.isSafeInteger(item.expires_at) && item.expires_at > 0
}

export class SessionStore {
  private readonly memory = new Map<string, SessionCredentials | null>()
  private readonly versions = new Map<string, number>()
  private io: Promise<unknown> = Promise.resolve()
  private disposed = false

  /**
   * @brief Ghi nhận thư mục và dịch vụ mã hóa hệ điều hành cho kho phiên.
   * @param directory Thư mục chứa tệp phiên đã mã hóa.
   * @param encryption API mã hóa/giải mã tương thích Electron safeStorage.
   * @param platform Hệ điều hành dùng để quyết định backend lưu trữ có an toàn hay không.
   */
  constructor(private readonly directory: string, private readonly encryption: TokenEncryption,
    private readonly platform: string = process.platform) {
    // Bước 1: Ghi nhận các tham số thành thuộc tính qua parameter properties; chưa thực hiện I/O.
  }

  /**
   * @brief Lưu credentials vào bộ nhớ và thử ghi bản mã theo server identity.
   * @param identity Định danh server dùng phân vùng thông tin khôi phục phiên.
   * @param credentials Token khôi phục và thời điểm hết hạn, hoặc null để xóa khỏi bộ nhớ.
   * @return Promise hoàn tất lượt lưu tuần tự; có thể chỉ lưu trong RAM nếu thiếu backend phù hợp.
   */
  saveSessionCredentials(identity: string, credentials: SessionCredentials): Promise<void> {
    // Bước 1: Kiểm tra identity và credentials, sao chép dữ liệu vào cache.
    const file = this.file(identity)
    if (!credentialsValid(credentials)) throw new Error('Invalid session credentials')
    const copy = { resume_token: credentials.resume_token, expires_at: credentials.expires_at }
    this.memory.set(identity, copy)
    // Bước 2: Tăng phiên bản để lượt lưu cũ không ghi đè sau thay đổi mới.
    const version = this.bump(identity)
    // Bước 3: Xếp I/O: xóa tệp cũ, kiểm tra backend/phiên bản rồi mã hóa và ghi qua tệp tạm.
    return this.serial(async () => {
      this.remove(file)
      if (this.disposed || !await this.canPersist() || version !== this.versions.get(identity)) return
      const temporary = `${file}.${randomUUID()}.tmp`
      try {
        const encrypted = await this.encryption.encryptStringAsync(JSON.stringify({ identity, credentials: copy }))
        if (this.disposed || version !== this.versions.get(identity)) return
        mkdirSync(this.directory, { recursive: true, mode: 0o700 })
        writeFileSync(temporary, encrypted, { mode: 0o600, flag: 'wx' })
        renameSync(temporary, file)
      } catch { this.remove(temporary) } // Mã hóa hoặc ghi thất bại thì dọn tệp tạm. Bản trong RAM vẫn dùng được trong phiên này.
    })
  }

  /**
   * @brief Đọc credentials từ cache hoặc tệp mã hóa của server.
   * @param identity Định danh server dùng phân vùng thông tin khôi phục phiên.
   * @return Promise chứa bản sao credentials hoặc null khi chưa có/không thể dùng kho.
   */
  loadSessionCredentials(identity: string): Promise<SessionCredentials | null> {
    // Bước 1: Xác định tệp từ identity hợp lệ.
    const file = this.file(identity)
    // Bước 2: Xếp lượt đọc: ưu tiên cache, kiểm tra backend, giải mã và kiểm tra identity/phiên bản.
    return this.serial(async () => {
      const cached = this.memory.get(identity)
      if (this.disposed) return null
      if (this.memory.has(identity)) return cached ? { ...cached } : null
      const version = this.versions.get(identity)
      if (!await this.canPersist()) return null
      try {
        // Giới hạn kích thước trước khi đọc và giải mã vì tệp lưu trên máy có thể bị thay đổi.
        if (statSync(file).size > 16384) throw new Error('Invalid session file')
        const decrypted = await this.encryption.decryptStringAsync(readFileSync(file))
        // Trong lúc chờ giải mã, người dùng có thể đã đăng xuất. Không đưa token cũ trở lại bộ nhớ.
        if (this.disposed || version !== this.versions.get(identity)) return null
        const value = JSON.parse(decrypted.result)
        // Dù giải mã được, vẫn từ chối token thuộc máy chủ khác hoặc sai định dạng.
        if (value?.identity !== identity || !credentialsValid(value.credentials)) throw new Error('Invalid session file')
        const copy = { resume_token: value.credentials.resume_token, expires_at: value.credentials.expires_at }
        this.memory.set(identity, copy)
        // Bước 3: Nếu hệ điều hành yêu cầu, thử mã hóa lại khi phiên bản vẫn còn hiện hành.
        if (decrypted.shouldReEncrypt) {
          try {
            const encrypted = await this.encryption.encryptStringAsync(JSON.stringify({ identity, credentials: copy }))
            if (!this.disposed && version === this.versions.get(identity)) writeFileSync(file, encrypted, { mode: 0o600 })
          } catch {} // Lỗi mã hóa lại không làm mất hiệu lực của dữ liệu vừa giải mã và kiểm tra thành công.
        }
        return this.disposed || version !== this.versions.get(identity) ? null : { ...copy }
      } catch (error) {
        // Bước 4: Giữ tệp khi backend tạm thời không sẵn sàng; xóa tệp không hợp lệ với lỗi khác.
        if (error && typeof error === 'object' && 'isTemporarilyUnavailable' in error && error.isTemporarilyUnavailable === true) return null
        this.remove(file)
        return null
      }
    })
  }

  /**
   * @brief Xóa thông tin khôi phục của một server.
   * @param identity Định danh server dùng phân vùng thông tin khôi phục phiên.
   * @return Promise hoàn tất lượt xóa tệp sau các I/O đã xếp.
   */
  clearSessionCredentials(identity: string): Promise<void> {
    // Bước 1: Đánh dấu cache đã xóa và tăng phiên bản để chặn lượt lưu cũ.
    this.memory.set(identity, null)
    this.bump(identity)
    // Bước 2: Xác định tệp rồi xếp tác vụ xóa tuần tự.
    const file = this.file(identity)
    return this.serial(async () => { this.remove(file) })
  }

  /**
   * @brief Ngừng dùng kho và chờ các tác vụ I/O đã xếp.
   * @return Promise hoàn tất khi hàng đợi I/O kết thúc.
   */
  dispose(): Promise<void> {
    // Bước 1: Đánh dấu ngừng hoạt động để tác vụ cũ không tiếp tục áp dụng kết quả.
    this.disposed = true;
    // Bước 2: Xóa cache RAM và chờ chuỗi I/O đang có.
    this.memory.clear(); return this.io.then(() => {})
  }

  /**
   * @brief Tăng phiên bản credentials của một server.
   * @param identity Định danh server dùng phân vùng thông tin khôi phục phiên.
   * @return Phiên bản mới sau khi cập nhật.
   */
  private bump(identity: string): number {
    // Bước 1: Tính phiên bản kế tiếp từ mốc hiện có.
    const version = (this.versions.get(identity) ?? 0) + 1
    // Bước 2: Lưu và trả phiên bản để tác vụ bất đồng bộ tự kiểm tra.
    this.versions.set(identity, version)
    return version
  }

  /**
   * @brief Xếp tác vụ kho phiên sau lượt I/O trước đó.
   * @param task Tác vụ bất đồng bộ cần xếp lịch hoặc thực thi tuần tự.
   * @return Promise riêng của tác vụ, vẫn giữ lỗi cho bên gọi.
   */
  private serial<T>(task: () => Promise<T>): Promise<T> {
    // Bước 1: Nối tác vụ vào chuỗi I/O hiện tại.
    const result = this.io.then(task)
    // Bước 2: Cô lập lỗi trong đuôi hàng đợi để lượt sau vẫn chạy, rồi trả Promise gốc.
    this.io = result.catch(() => {})
    return result
  }

  /**
   * @brief Tạo đường dẫn tệp phiên chỉ từ identity hợp lệ.
   * @param identity Định danh server dùng phân vùng thông tin khôi phục phiên.
   * @return Đường dẫn tệp .bin trong thư mục kho.
   */
  private file(identity: string): string {
    // Bước 1: Chỉ cho phép identity hex 64 ký tự trước khi ghép đường dẫn.
    // Chỉ cho phép chuỗi định danh đã chuẩn hóa làm tên tệp để đường dẫn luôn nằm trong thư mục phiên.
    if (!/^[0-9a-f]{64}$/.test(identity)) throw new Error('Invalid server identity')
    // Bước 2: Trả đường dẫn tệp mã hóa theo identity.
    return join(this.directory, `${identity}.bin`)
  }

  /**
   * @brief Kiểm tra khả năng dùng kho mã hóa hệ điều hành.
   * @return Promise true nếu có mã hóa và backend Linux thuộc danh sách cho phép.
   */
  private async canPersist(): Promise<boolean> {
    // Bước 1: Hỏi API mã hóa và kiểm tra backend Linux; trả false nếu backend không dùng được hoặc có lỗi.
    try {
      return await this.encryption.isAsyncEncryptionAvailable() && (this.platform !== 'linux'
        || ['gnome_libsecret', 'kwallet', 'kwallet5', 'kwallet6'].includes(this.encryption.getSelectedStorageBackend()))
    } catch { return false } // Nếu không xác định được khả năng mã hóa an toàn, chỉ lưu trong bộ nhớ.
  }

  /**
   * @brief Xóa tệp phiên và phân biệt trường hợp tệp đã không tồn tại.
   * @param file Đường dẫn tệp nội bộ cần thao tác.
   */
  private remove(file: string): void {
    // Bước 1: Xóa tệp; bỏ ENOENT, còn lỗi khác báo không thể xóa phiên lưu.
    try { unlinkSync(file) } catch (error) {
      // ENOENT đã đạt mục tiêu xóa. Lỗi khác phải báo vì token có thể vẫn còn trên đĩa.
      if ((error as NodeJS.ErrnoException).code !== 'ENOENT') throw new Error('Cannot clear stored session')
    }
  }
}
