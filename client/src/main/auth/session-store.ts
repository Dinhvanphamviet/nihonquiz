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

export function serverIdentity(config: ConnectionConfig): string {
  return createHash('sha256').update(JSON.stringify([
    config.host.toLowerCase(), config.port, config.serverName.toLowerCase(),
    createHash('sha256').update(config.ca).digest('hex'),
  ])).digest('hex')
}

function credentialsValid(value: unknown): value is SessionCredentials {
  if (!value || typeof value !== 'object') return false
  const item = value as SessionCredentials
  return typeof item.resume_token === 'string' && /^[0-9a-f]{64}$/.test(item.resume_token)
    && Number.isSafeInteger(item.expires_at) && item.expires_at > 0
}

export class SessionStore {
  private readonly memory = new Map<string, SessionCredentials | null>()
  private readonly versions = new Map<string, number>()
  private io: Promise<unknown> = Promise.resolve()
  private disposed = false

  constructor(private readonly directory: string, private readonly encryption: TokenEncryption,
    private readonly platform: string = process.platform) {}

  saveSessionCredentials(identity: string, credentials: SessionCredentials): Promise<void> {
    const file = this.file(identity)
    if (!credentialsValid(credentials)) throw new Error('Invalid session credentials')
    const copy = { resume_token: credentials.resume_token, expires_at: credentials.expires_at }
    this.memory.set(identity, copy)
    const version = this.bump(identity)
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
      } catch { this.remove(temporary) }
    })
  }

  loadSessionCredentials(identity: string): Promise<SessionCredentials | null> {
    const file = this.file(identity)
    return this.serial(async () => {
      const cached = this.memory.get(identity)
      if (this.disposed) return null
      if (this.memory.has(identity)) return cached ? { ...cached } : null
      const version = this.versions.get(identity)
      if (!await this.canPersist()) return null
      try {
        if (statSync(file).size > 16384) throw new Error('Invalid session file')
        const decrypted = await this.encryption.decryptStringAsync(readFileSync(file))
        if (this.disposed || version !== this.versions.get(identity)) return null
        const value = JSON.parse(decrypted.result)
        if (value?.identity !== identity || !credentialsValid(value.credentials)) throw new Error('Invalid session file')
        const copy = { resume_token: value.credentials.resume_token, expires_at: value.credentials.expires_at }
        this.memory.set(identity, copy)
        if (decrypted.shouldReEncrypt) {
          try {
            const encrypted = await this.encryption.encryptStringAsync(JSON.stringify({ identity, credentials: copy }))
            if (!this.disposed && version === this.versions.get(identity)) writeFileSync(file, encrypted, { mode: 0o600 })
          } catch {}
        }
        return this.disposed || version !== this.versions.get(identity) ? null : { ...copy }
      } catch (error) {
        if (error && typeof error === 'object' && 'isTemporarilyUnavailable' in error && error.isTemporarilyUnavailable === true) return null
        this.remove(file)
        return null
      }
    })
  }

  clearSessionCredentials(identity: string): Promise<void> {
    this.memory.set(identity, null)
    this.bump(identity)
    const file = this.file(identity)
    return this.serial(async () => { this.remove(file) })
  }

  dispose(): Promise<void> { this.disposed = true; this.memory.clear(); return this.io.then(() => {}) }

  private bump(identity: string): number {
    const version = (this.versions.get(identity) ?? 0) + 1
    this.versions.set(identity, version)
    return version
  }

  private serial<T>(task: () => Promise<T>): Promise<T> {
    const result = this.io.then(task)
    this.io = result.catch(() => {})
    return result
  }

  private file(identity: string): string {
    if (!/^[0-9a-f]{64}$/.test(identity)) throw new Error('Invalid server identity')
    return join(this.directory, `${identity}.bin`)
  }

  private async canPersist(): Promise<boolean> {
    try {
      return await this.encryption.isAsyncEncryptionAvailable() && (this.platform !== 'linux'
        || ['gnome_libsecret', 'kwallet', 'kwallet5', 'kwallet6'].includes(this.encryption.getSelectedStorageBackend()))
    } catch { return false }
  }

  private remove(file: string): void {
    try { unlinkSync(file) } catch (error) {
      if ((error as NodeJS.ErrnoException).code !== 'ENOENT') throw new Error('Cannot clear stored session')
    }
  }
}
