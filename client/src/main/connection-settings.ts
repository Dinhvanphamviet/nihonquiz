import { randomUUID } from 'node:crypto'
import { mkdirSync, readFileSync, renameSync, statSync, unlinkSync, writeFileSync } from 'node:fs'
import { dirname } from 'node:path'
import type { ConnectionSettings } from '../shared/ipc'
import { normalizeConnectionSettings } from '../shared/validation'
import { loadConnectionConfig } from './config'
import { RequestError } from './network/request'

export class ConnectionSettingsStore {
  constructor(private readonly file: string, private readonly envFile: string,
    private readonly env: NodeJS.ProcessEnv = process.env) {}

  get(): ConnectionSettings | null {
    return this.readSaved() ?? null
  }

  loadConfig() {
    return loadConnectionConfig(this.env, this.envFile, this.readSaved())
  }

  save(input: ConnectionSettings): void {
    const result = normalizeConnectionSettings(input)
    if (!result.ok) throw new RequestError('INVALID_PAYLOAD', 'Invalid endpoint')
    mkdirSync(dirname(this.file), { recursive: true })
    const temporary = `${this.file}.${randomUUID()}.tmp`
    try {
      writeFileSync(temporary, JSON.stringify(result.value), { encoding: 'utf8', flag: 'wx', mode: 0o600 })
      renameSync(temporary, this.file)
    } finally {
      try { unlinkSync(temporary) } catch { /* Renamed or never created. */ }
    }
  }

  private readSaved(): ConnectionSettings | undefined {
    let text: string
    try {
      if (statSync(this.file).size > 4096) throw new Error('Invalid settings size')
      text = readFileSync(this.file, 'utf8')
    } catch (error) {
      if ((error as NodeJS.ErrnoException).code === 'ENOENT') return undefined
      throw new RequestError('CONFIGURATION_ERROR', 'Cannot read connection settings')
    }
    try {
      const result = normalizeConnectionSettings(JSON.parse(text))
      if (!result.ok) throw new Error('Invalid settings')
      return result.value
    } catch { throw new RequestError('CONFIGURATION_ERROR', 'Invalid stored connection settings') }
  }
}
