import { X509Certificate } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { isIP } from 'node:net'
import { dirname, resolve } from 'node:path'
import { parseEnv } from 'node:util'
import { RequestError } from './network/request'
import type { ConnectionSettings } from '../shared/ipc'

export interface ConnectionConfig {
  host: string
  port: number
  ca: Buffer
  serverName: string
}

function validHost(value: string): boolean {
  return isIP(value) !== 0 || (value.length <= 253 && value.split('.').every(label =>
    /^[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?$/.test(label)))
}

const configKeys = ['NIHONQUIZ_HOST', 'NIHONQUIZ_PORT', 'NIHONQUIZ_CA_PATH', 'NIHONQUIZ_SERVER_NAME'] as const

function readSettings(env: NodeJS.ProcessEnv, envFilePath: string): NodeJS.ProcessEnv {
  let fileSettings: NodeJS.ProcessEnv = {}
  try { fileSettings = parseEnv(readFileSync(envFilePath, 'utf8')) } catch (error) {
    if ((error as NodeJS.ErrnoException).code !== 'ENOENT') {
      throw new RequestError('CONFIGURATION_ERROR', 'Cannot read the connection configuration file')
    }
  }
  const settings: NodeJS.ProcessEnv = {}
  for (const key of configKeys) settings[key] = env[key] ?? fileSettings[key]
  return settings
}

export function loadConnectionConfig(
  env: NodeJS.ProcessEnv = process.env,
  envFilePath = resolve(process.cwd(), '.env'),
  endpoint?: ConnectionSettings,
): ConnectionConfig | null {
  const settings = readSettings(env, envFilePath)
  if (!endpoint && configKeys.every(key => settings[key] === undefined)) return null
  const host = endpoint?.host ?? settings.NIHONQUIZ_HOST ?? 'localhost'
  const portText = endpoint ? String(endpoint.port) : settings.NIHONQUIZ_PORT ?? '8443'
  const serverName = settings.NIHONQUIZ_SERVER_NAME ?? host
  const caPath = settings.NIHONQUIZ_CA_PATH
  const port = Number(portText)
  if (!validHost(host) || !validHost(serverName) || !/^\d+$/.test(portText)
    || !Number.isInteger(port) || port < 1 || port > 65535 || !caPath?.trim()) {
    throw new RequestError('CONFIGURATION_ERROR', 'Configure a valid host, port and CA certificate path')
  }
  try {
    const ca = readFileSync(resolve(dirname(envFilePath), caPath))
    const certificates = ca.toString('utf8').match(/-----BEGIN CERTIFICATE-----[\s\S]*?-----END CERTIFICATE-----/g)
    if (!certificates?.length) throw new Error()
    for (const certificate of certificates) new X509Certificate(certificate)
    return { host, port, ca, serverName }
  } catch {
    throw new RequestError('CONFIGURATION_ERROR', 'Cannot load the configured CA certificates')
  }
}
