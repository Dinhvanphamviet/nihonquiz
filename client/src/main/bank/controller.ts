import { createHash } from 'node:crypto'
import type { AuthController } from '../auth/controller'
import type { TcpClient } from '../network/tcp-client'
import { RequestError } from '../network/request'
import { requestChecks, record } from '../network/wireValidation'
import type { IpcResult, BankUploadProgress } from '../../shared/ipc'
import type { AssetMetadata } from '../../shared/models'
import type { BankAction, RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { DEFAULT_BANK_MAX_FILE_BYTES } from '../../shared/protocol'
import { BANK_METHODS } from '../../shared/channels'
export type BankMethodAction = typeof BANK_METHODS[keyof typeof BANK_METHODS]
type Send = <A extends BankAction>(action: A, input: RequestPayloads[A]) => Promise<ResponsePayloads[A]>
const writes = new Set<BankAction>(['BANK_CREATE_GROUP', 'BANK_UPDATE_GROUP', 'BANK_SET_GROUP_ACTIVE'])
const messages: Record<string, string> = {
  AUTH_REQUIRED: 'Vui lòng đăng nhập lại.', INVALID_SESSION: 'Phiên đăng nhập đã kết thúc. Vui lòng đăng nhập lại.',
  FORBIDDEN: 'Chỉ quản trị viên được quản lý kho câu hỏi.', CONNECTION_CLOSED: 'Kết nối đã thay đổi. Hãy kết nối lại rồi tải lại kho.',
  INVALID_PAYLOAD: 'Thông tin chưa hợp lệ. Hãy kiểm tra nội dung, lựa chọn, chủ đề và các mã tham chiếu.',
  QUESTION_NOT_FOUND: 'Nhóm câu hỏi không còn tồn tại. Hãy tải lại danh sách.', ASSET_NOT_FOUND: 'Không tìm thấy tệp media.',
  INVALID_STATE: 'Thao tác không còn phù hợp. Hãy tải lại dữ liệu trước khi thử lại.',
  SERVER_BUSY: 'Máy chủ đang bận. Vui lòng thử lại sau.', REQUEST_LIMIT: 'Có nhiều yêu cầu đang chờ. Vui lòng chờ một chút.',
  REQUEST_TIMEOUT: 'Máy chủ phản hồi chậm. Vui lòng tải lại dữ liệu.',
  PAYLOAD_TOO_LARGE: 'Dữ liệu quá lớn. Tệp tải lên hoặc xem trước tối đa 100 MB; nội dung nhóm cũng cần nằm trong giới hạn máy chủ.',
  OUTCOME_UNKNOWN: 'Chưa xác nhận được kết quả. Hãy tải lại kho và kiểm tra trước khi thực hiện lại.',
  UPLOAD_CANCELLED: 'Đã hủy tải tệp lên.', INTERNAL_ERROR: 'Chưa thể hoàn tất thao tác với kho. Vui lòng thử lại.',
}
const failure = (code: string): IpcResult<never> => ({ ok: false, error: { code, message: messages[code] ?? messages.INTERNAL_ERROR, details: {} } })

/** Fixed admin APIs; tokens, upload IDs, file paths and raw transport remain in Main. */
export class BankController {
  private epoch = 0
  private disposed = false
  private writing = false
  private previewing = false
  private upload: { id?: string; cancelled: boolean; finishing: boolean } | null = null
  private readonly progress = new Set<(value: BankUploadProgress) => void>()
  private readonly unsubscribe: () => void
  constructor(private readonly network: TcpClient, private readonly auth: AuthController) {
    this.unsubscribe = auth.onAuthState(() => { ++this.epoch })
  }
  onProgress(listener: (value: BankUploadProgress) => void): () => void {
    this.progress.add(listener); return () => { this.progress.delete(listener) }
  }
  private async run<T>(write: boolean, operation: (send: Send, current: () => boolean) => Promise<T>): Promise<IpcResult<T>> {
    if (this.disposed || this.network.state !== 'connected') return failure('CONNECTION_CLOSED')
    const state = this.auth.getAuthState()
    if (state.status !== 'authenticated') return failure('AUTH_REQUIRED')
    if (state.user?.role !== 'admin') return failure('FORBIDDEN')
    if (write && this.writing) return failure('INVALID_STATE')
    const epoch = this.epoch, generation = this.network.connectionGeneration
    const current = () => !this.disposed && this.epoch === epoch && this.network.connectionGeneration === generation
      && this.network.state === 'connected' && this.auth.getAuthState().status === 'authenticated'
    let sent = false
    if (write) this.writing = true
    const send: Send = async (action, input) => {
      if (!current()) throw new RequestError('CONNECTION_CLOSED', '', write && sent)
      sent = true
      const data = await this.network.sendRequest(action, input)
      if (!current()) throw new RequestError('CONNECTION_CLOSED', '', write)
      return data
    }
    try { return { ok: true, data: await operation(send, current) } }
    catch (error) {
      const same = current()
      if (same) this.auth.handleAuthenticatedRequestFailure(error, generation)
      const uncertain = write && sent && (!same || error instanceof RequestError && error.outcomeUnknown)
      const code = uncertain ? 'OUTCOME_UNKNOWN' : !same ? 'CONNECTION_CLOSED' : error instanceof RequestError && Object.hasOwn(messages, error.code)
        ? error.code : 'INTERNAL_ERROR'
      return failure(code)
    } finally { if (write) this.writing = false }
  }
  call<A extends BankMethodAction>(action: A, input: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    if (!requestChecks[action](input)) return Promise.resolve(failure('INVALID_PAYLOAD'))
    return this.run(writes.has(action), send => send(action, input))
  }
  cancelUpload(): IpcResult<Record<string, never>> {
    if (this.disposed || this.network.state !== 'connected') return failure('CONNECTION_CLOSED')
    if (this.auth.getAuthState().status !== 'authenticated') return failure('AUTH_REQUIRED')
    if (this.auth.getAuthState().user?.role !== 'admin') return failure('FORBIDDEN')
    if (!this.upload || this.upload.finishing) return failure('INVALID_STATE')
    this.upload.cancelled = true
    return { ok: true, data: {} }
  }
  async uploadAsset(input: unknown): Promise<IpcResult<AssetMetadata>> {
    if (!record(input) || !(input.bytes instanceof Uint8Array) || !input.bytes.byteLength
      || (input.kind !== 'image' && input.kind !== 'audio') || typeof input.media_type !== 'string') return failure('INVALID_PAYLOAD')
    if (input.bytes.byteLength > DEFAULT_BANK_MAX_FILE_BYTES) return failure('PAYLOAD_TOO_LARGE')
    if (this.disposed || this.network.state !== 'connected') return failure('CONNECTION_CLOSED')
    if (this.auth.getAuthState().status !== 'authenticated') return failure('AUTH_REQUIRED')
    if (this.auth.getAuthState().user?.role !== 'admin') return failure('FORBIDDEN')
    if (this.upload || this.writing) return failure('INVALID_STATE')
    const bytes = Buffer.from(input.bytes), kind = input.kind, media_type = input.media_type
    if (!requestChecks.BANK_UPLOAD_BEGIN({ kind, media_type, byte_size: bytes.length })) return failure('INVALID_PAYLOAD')
    const state = { id: undefined as string | undefined, cancelled: false, finishing: false }
    this.upload = state
    try { return await this.run(true, async (send, current) => {
      const check = () => { if (state.cancelled) throw new RequestError('UPLOAD_CANCELLED', '') }
      const notify = (sent: number, phase: BankUploadProgress['phase']) => {
        if (current()) for (const listener of this.progress) { try { listener({ sent, total: bytes.length, phase }) } catch {} }
      }
      try {
        check()
        const begin = await send('BANK_UPLOAD_BEGIN', { kind, media_type, byte_size: bytes.length })
        state.id = begin.upload_id
        if (begin.next_offset !== 0 || begin.byte_size !== bytes.length) throw new RequestError('INTERNAL_ERROR', '')
        notify(0, 'uploading')
        for (let offset = 0; offset < bytes.length;) {
          check()
          const chunk = bytes.subarray(offset, offset + 49152)
          const next: ResponsePayloads['BANK_UPLOAD_CHUNK'] = await send('BANK_UPLOAD_CHUNK', { upload_id: state.id, offset, data_base64: chunk.toString('base64') })
          if (next.upload_id !== state.id || next.byte_size !== bytes.length || next.next_offset !== offset + chunk.length)
            throw new RequestError('INTERNAL_ERROR', '')
          offset = next.next_offset; notify(offset, 'uploading')
        }
        check(); state.finishing = true; notify(bytes.length, 'finishing')
        const { asset } = await send('BANK_UPLOAD_FINISH', { upload_id: state.id })
        if (asset.byte_size !== bytes.length || asset.kind !== kind || asset.sha256 !== createHash('sha256').update(bytes).digest('hex'))
          throw new RequestError('OUTCOME_UNKNOWN', '')
        return asset
      } catch (error) {
        // Never replay BEGIN/CHUNK/FINISH; only best-effort cleanup on the same live identity.
        if (state.id && current()) { try { await send('BANK_UPLOAD_ABORT', { upload_id: state.id }) } catch {} }
        throw error
      }
    }) } finally { if (this.upload === state) this.upload = null }
  }
  async previewAsset(input: unknown): Promise<IpcResult<{ metadata: AssetMetadata; bytes: Uint8Array }>> {
    if (!record(input) || typeof input.asset_id !== 'string' || !input.asset_id || this.previewing) return failure('INVALID_PAYLOAD')
    const id = input.asset_id
    this.previewing = true
    try { return await this.run(false, async send => {
      let metadata: AssetMetadata | undefined
      for (let offset = 0; !metadata;) {
        const page = await send('BANK_LIST_ASSETS', { limit: 100, offset })
        metadata = page.items.find(item => item.id === id)
        if (metadata || !page.has_more) break
        if (!page.items.length || page.offset !== offset) throw new RequestError('INTERNAL_ERROR', '')
        offset += page.items.length
      }
      if (!metadata) throw new RequestError('ASSET_NOT_FOUND', '')
      if (metadata.byte_size > DEFAULT_BANK_MAX_FILE_BYTES) throw new RequestError('PAYLOAD_TOO_LARGE', '')
      const bytes = Buffer.alloc(metadata.byte_size)
      for (let offset = 0; offset < bytes.length;) {
        const chunk = await send('BANK_GET_ASSET_CHUNK', { asset_id: id, offset, length: 49152 })
        const data = Buffer.from(chunk.data_base64, 'base64')
        if (chunk.asset_id !== id || chunk.offset !== offset || chunk.byte_size !== bytes.length || !data.length
          || data.length > 49152 || offset + data.length > bytes.length || data.toString('base64') !== chunk.data_base64
          || chunk.eof !== (offset + data.length === bytes.length)) throw new RequestError('INTERNAL_ERROR', '')
        data.copy(bytes, offset); offset += data.length
      }
      if (createHash('sha256').update(bytes).digest('hex') !== metadata.sha256) throw new RequestError('INTERNAL_ERROR', '')
      return { metadata, bytes: new Uint8Array(bytes) }
    }) } finally { this.previewing = false }
  }
  dispose(): void { this.disposed = true; ++this.epoch; this.unsubscribe(); this.progress.clear(); if (this.upload) this.upload.cancelled = true }
}
