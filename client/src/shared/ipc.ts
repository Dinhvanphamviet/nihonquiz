import type { AppError } from './errors'
import type { AssetMetadata, User } from './models'
import type { BankAction, Action, EventName, EventPayloads, RequestPayloads, ResponsePayloads } from './protocol'

export type IpcResult<T> = { ok: true; data: T } | { ok: false; error: AppError }
export type ConnectionState = 'disconnected' | 'connecting' | 'connected' | 'reconnecting'
export interface ConnectionStatus { state: ConnectionState; message: string | null }
export interface ConnectionSettings { host: string; port: number }
export interface AuthState { status: 'unauthenticated' | 'restoring' | 'authenticated'; user: User | null }
export type Unsubscribe = () => void
/* IPC cung cấp từng phương thức cụ thể; không mở cầu nối sendRequest(action, payload) tùy ý. */
export type PublicAction = Exclude<Action,
  'HELLO' | 'PING' | 'RESUME_SESSION' | 'LOGIN' | 'REGISTER' | 'GET_ASSET'
  | 'BANK_GET_ASSET_CHUNK' | 'BANK_UPLOAD_BEGIN' | 'BANK_UPLOAD_CHUNK' | 'BANK_UPLOAD_FINISH' | 'BANK_UPLOAD_ABORT'>
export type PublicCall<A extends PublicAction> = RequestPayloads[A] extends Record<string, never>
  ? (input?: RequestPayloads[A]) => Promise<IpcResult<ResponsePayloads[A]>>
  : (input: RequestPayloads[A]) => Promise<IpcResult<ResponsePayloads[A]>>
export type PublicEventListener<E extends EventName> = (payload: EventPayloads[E]) => void
export interface AssetResource { metadata: AssetMetadata; bytes: Uint8Array }

export type BankCall<A extends Extract<PublicAction, BankAction>> = PublicCall<A>

export interface BankUploadProgress { sent: number; total: number; phase: 'uploading' | 'finishing' }
