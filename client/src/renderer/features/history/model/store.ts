import type { DesktopAPI } from '@shared/desktop'
import type { AuthState, ConnectionStatus } from '@shared/ipc'
import type { Result } from '@shared/models'

type HistoryAPI = Pick<DesktopAPI, 'getHistory' | 'getAuthState' | 'onAuthState'
  | 'getConnectionStatus' | 'onConnectionStatus' | 'onExamClosed' | 'onAttemptSubmitted'>
export interface HistorySnapshot { results: Result[]; loading: boolean; error: string; loaded: number }
const changed = 'Lịch sử vừa thay đổi trong lúc tải. Vui lòng tải lại để cập nhật đầy đủ.'

/** Load every server page before publishing statistics; never expose a partial total. */
export class HistoryStore {
  private value: HistorySnapshot = { results: [], loading: true, error: '', loaded: 0 }
  private listeners = new Set<() => void>()
  private active = false
  private revision = 0
  private authRevision = 0
  private connectionRevision = 0
  private auth: AuthState | null = null
  private connection: ConnectionStatus | null = null
  constructor(private readonly api: HistoryAPI) {}
  snapshot = (): HistorySnapshot => this.value
  subscribe = (listener: () => void): (() => void) => {
    this.listeners.add(listener)
    return () => { this.listeners.delete(listener) }
  }
  private set(value: HistorySnapshot): void { this.value = value; this.listeners.forEach(listener => listener()) }
  start = (): (() => void) => {
    this.active = true
    const off = [
      this.api.onAuthState(auth => { ++this.authRevision; this.auth = auth; void this.reload() }),
      this.api.onConnectionStatus(connection => {
        ++this.connectionRevision; this.connection = connection; void this.reload()
      }),
      this.api.onExamClosed(() => { void this.reload() }),
      this.api.onAttemptSubmitted(({ result }) => {
        if (this.auth?.user?.id === result.user_id) void this.reload()
      }),
    ]
    void this.reload()
    return () => { this.active = false; ++this.revision; off.forEach(unsubscribe => unsubscribe()) }
  }
  reload = async (): Promise<void> => {
    const revision = ++this.revision
    const current = (): boolean => this.active && revision === this.revision
    if (!current()) return
    // Invalidate rows/dialogs immediately, including while auth/connection snapshots are pending.
    this.set({ results: [], loading: true, error: '', loaded: 0 })
    const authRevision = this.authRevision, connectionRevision = this.connectionRevision
    try {
      const [auth, connection] = await Promise.all([this.api.getAuthState(), this.api.getConnectionStatus()])
      if (!current()) return
      if (authRevision === this.authRevision) this.auth = auth
      if (connectionRevision === this.connectionRevision) this.connection = connection
      if (this.auth?.status !== 'authenticated' || !this.auth.user)
        throw new Error('Vui lòng đăng nhập lại để xem lịch sử.')
      if (this.connection?.state !== 'connected')
        throw new Error('Chưa kết nối máy chủ. Hãy kết nối lại rồi tải lịch sử.')
      const userId = this.auth.user.id
      const all: Result[] = [], ids = new Set<number>()
      let firstPage: Result[] = []
      let paged = false
      for (let offset = 0; ; offset += 100) {
        const response = await this.api.getHistory({ limit: 100, offset })
        if (!current()) return
        if (!response.ok) throw new Error(this.message(response.error.code))
        const page = response.data
        if (page.limit !== 100 || page.offset !== offset || page.items.length > 100
          || (page.has_more && page.items.length !== 100)) throw new Error(changed)
        if (offset === 0) firstPage = page.items
        for (const result of page.items) {
          if (result.user_id !== userId || ids.has(result.exam_id)) throw new Error(changed)
          ids.add(result.exam_id); all.push(result)
        }
        this.set({ results: [], loading: true, error: '', loaded: all.length })
        if (!page.has_more) break
        paged = true
      }
      // Offset pages have independent snapshots. Detect a new leading row while paging,
      // rather than silently showing duplicates or calling an incomplete set the whole history.
      if (paged) {
        const response = await this.api.getHistory({ limit: 100, offset: 0 })
        if (!current()) return
        if (!response.ok) throw new Error(this.message(response.error.code))
        if (JSON.stringify(response.data.items) !== JSON.stringify(firstPage)) throw new Error(changed)
      }
      if (!current()) return
      all.sort((a, b) => b.submitted_at - a.submitted_at || b.exam_id - a.exam_id)
      this.set({ results: all, loading: false, error: '', loaded: all.length })
    } catch (error) {
      if (current()) this.set({ results: [], loading: false, loaded: 0,
        error: error instanceof Error && this.safeMessages.has(error.message) ? error.message
          : 'Chưa tải được lịch sử. Vui lòng thử lại.' })
    }
  }
  private readonly safeMessages = new Set([
    changed, 'Vui lòng đăng nhập lại để xem lịch sử.',
    'Chưa kết nối máy chủ. Hãy kết nối lại rồi tải lịch sử.',
    'Máy chủ đang bận. Vui lòng thử lại sau.',
    'Máy chủ phản hồi chậm. Vui lòng tải lại lịch sử.',
    'Lịch sử có dữ liệu quá lớn. Vui lòng liên hệ người quản lý máy chủ.',
    'Kết nối đã thay đổi. Vui lòng kết nối lại rồi tải lịch sử.',
    'Chưa tải được lịch sử. Vui lòng thử lại.',
  ])
  private message(code: string): string {
    switch (code) {
      case 'AUTH_REQUIRED': case 'INVALID_SESSION': return 'Vui lòng đăng nhập lại để xem lịch sử.'
      case 'CONNECTION_CLOSED': return 'Kết nối đã thay đổi. Vui lòng kết nối lại rồi tải lịch sử.'
      case 'SERVER_BUSY': return 'Máy chủ đang bận. Vui lòng thử lại sau.'
      case 'REQUEST_TIMEOUT': return 'Máy chủ phản hồi chậm. Vui lòng tải lại lịch sử.'
      case 'PAYLOAD_TOO_LARGE': return 'Lịch sử có dữ liệu quá lớn. Vui lòng liên hệ người quản lý máy chủ.'
      default: return 'Chưa tải được lịch sử. Vui lòng thử lại.'
    }
  }
}
