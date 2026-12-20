import type { DesktopAPI } from '@shared/desktop'
import type { AuthState, IpcResult } from '@shared/ipc'
import type { Member, Page, RoomSummary } from '@shared/models'
import type { RequestPayloads, ResponsePayloads } from '@shared/protocol'
import { LiveQuery } from './liveQuery'
import { RoomAccess } from './roomAccess'

export async function unwrap<T>(promise: Promise<IpcResult<T>>): Promise<T> {
  const result = await promise.catch(() => { throw new Error('Không thể liên lạc với ứng dụng. Vui lòng thử lại.') })
  if (!result.ok) throw Object.assign(new Error(result.error.message), { code: result.error.code })
  return result.data
}
type WriteActions = { createRoom: 'CREATE_ROOM'; joinRoom: 'JOIN_ROOM'; leaveRoom: 'LEAVE_ROOM'; startRoom: 'START_ROOM'; closeRoom: 'CLOSE_ROOM' }

export class RoomsStore {
  readonly access: RoomAccess
  readonly list: LiveQuery<RequestPayloads['LIST_ROOMS'], Page<RoomSummary>>
  readonly detail: LiveQuery<{ exam_id: number; offset: number }, { details: ResponsePayloads['GET_ROOM']; members: Page<Member> }>
  private state = { busy: false, notice: '', authLoading: false, authError: null as string | null }
  private readonly listeners = new Set<() => void>()
  private auth: AuthState = { status: 'unauthenticated', user: null }
  private identity = 0
  private userId: number | null = null
  private authVersion = 0
  private lifecycle = 0
  private started = false
  private authKnown = false
  private authReadPending = false
  private listVisible = false
  private roomId: number | null = null
  private filter: RequestPayloads['LIST_ROOMS'] = { limit: 6, offset: 0 }
  private unsubscribes: (() => void)[] = []
  constructor(readonly api: DesktopAPI) {
    this.access = new RoomAccess(api)
    this.list = new LiveQuery(this.filter, input => unwrap(api.listRooms(input)))
    this.detail = new LiveQuery({ exam_id: 0, offset: 0 }, async ({ exam_id, offset }) => {
      const identity = this.identity, version = this.authVersion
      const details = await unwrap(api.getRoom({ exam_id }))
      if (identity !== this.identity || version !== this.authVersion || this.roomId !== exam_id) throw new Error('Phòng đã thay đổi. Vui lòng tải lại.')
      const members = await unwrap(api.listRoomMembers({ exam_id, offset, limit: 20 }))
      return { details, members }
    })
  }
  snapshot = () => this.state
  subscribe = (listener: () => void): (() => void) => { this.listeners.add(listener); return () => { this.listeners.delete(listener) } }
  private publish(patch: Partial<typeof this.state>): void { this.state = { ...this.state, ...patch }; this.listeners.forEach(fn => fn()) }
  start(): () => void {
    this.started = true; this.authKnown = false
    const lifecycle = ++this.lifecycle
    this.unsubscribes = [
      this.list.subscribe(() => this.syncAccess()),
      this.api.onAuthState(state => { ++this.authVersion; this.acceptAuth(state) }),
      this.api.onRoomListUpdated(() => this.scheduleRoomListRefresh()),
      this.api.onRoomUpdated(event => this.roomEvent(event.exam_id)),
      this.api.onExamStarted(event => this.roomEvent(event.exam_id)),
      this.api.onExamClosed(event => this.roomEvent(event.exam_id)),
    ]
    void this.readAuth()
    return () => {
      if (lifecycle !== this.lifecycle) return
      this.started = false; ++this.lifecycle; this.authKnown = false; this.authReadPending = false
      this.unsubscribes.forEach(fn => fn()); this.unsubscribes = []
      this.list.activate(false); this.detail.activate(false); this.access.setRooms(null, null)
    }
  }
  private acceptAuth(state: AuthState): void {
    this.authKnown = true
    this.publish({ authLoading: false, authError: null })
    this.setAuth(state)
  }
  private async readAuth(): Promise<void> {
    if (!this.started || this.authReadPending) return
    const lifecycle = this.lifecycle, version = this.authVersion
    const current = () => this.started && lifecycle === this.lifecycle && version === this.authVersion
    this.authReadPending = true
    this.publish({ authLoading: true, authError: null })
    try {
      const state = await this.api.getAuthState()
      if (current()) this.acceptAuth(state)
    } catch {
      if (current()) this.publish({ authError: 'Chưa thể kiểm tra phiên đăng nhập. Vui lòng thử lại.' })
    } finally {
      if (lifecycle === this.lifecycle) {
        this.authReadPending = false
        if (current()) this.publish({ authLoading: false })
      }
    }
  }
  retryAuth(): void { if (!this.authKnown) void this.readAuth() }
  private syncAccess(): void {
    const list = this.list.snapshot()
    const ready = this.authKnown && this.auth.status === 'authenticated' && this.listVisible && !list.stale
    this.access.setRooms(ready ? list.data?.items ?? null : null, ready ? this.userId : null)
  }
  private setAuth(state: AuthState): void {
    const ready = state.status === 'authenticated'
    const changed = ready && (this.auth.status !== 'authenticated' || this.auth.user?.id !== state.user?.id)
    if (state.status === 'unauthenticated') { ++this.identity; this.userId = null; this.publish({ notice: '' }) }
    if (ready && state.user?.id !== this.userId) { ++this.identity; this.userId = state.user?.id ?? null; this.publish({ notice: '' }) }
    this.auth = state
    if (changed) { this.filter = { ...this.filter, offset: 0 }; this.list.setInput(this.filter); this.detail.setInput({ exam_id: this.roomId ?? 0, offset: 0 }) }
    this.list.activate(ready && this.listVisible)
    this.detail.activate(ready && this.roomId !== null)
  }
  showList(visible: boolean): void {
    this.listVisible = visible
    if (visible) { this.filter = { ...this.filter, offset: 0 }; this.list.setInput(this.filter) }
    this.list.activate(visible && this.authKnown && this.auth.status === 'authenticated')
  }
  setFilter(status?: RoomSummary['status']): void { this.filter = { limit: 6, offset: 0, ...(status ? { status } : {}) }; this.list.setInput(this.filter) }
  getFilter(): string { return this.filter.status ?? 'all' }
  page(offset: number): void { this.filter = { ...this.filter, offset }; this.list.setInput(this.filter) }
  scheduleRoomListRefresh(): void {
    // Keep the deadline of the first event, including while a request is pending.
    this.filter = { ...this.filter, offset: 0 }
    this.list.invalidate(300, this.filter)
  }
  refreshList(): void { this.filter = { ...this.filter, offset: 0 }; this.list.setInput(this.filter); this.retryAuth() }
  showRoom(examId: number | null): void {
    this.detail.activate(false)
    this.roomId = examId
    this.detail.setInput({ exam_id: examId ?? 0, offset: 0 })
    this.detail.activate(examId !== null && this.authKnown && this.auth.status === 'authenticated')
  }
  memberPage(offset: number): void { if (this.roomId) this.detail.setInput({ exam_id: this.roomId, offset }) }
  private roomEvent(examId: number): void {
    if (this.roomId === examId) this.detail.invalidate(0, { exam_id: examId, offset: 0 })
  }
  refreshRoom(): void { if (this.roomId) this.detail.setInput({ exam_id: this.roomId, offset: 0 }); this.retryAuth() }
  isCurrentRoom(examId: number): boolean { return this.roomId === examId }
  clearNotice(): void { this.publish({ notice: '' }) }
  async write<M extends keyof WriteActions>(method: M, input: RequestPayloads[WriteActions[M]]): Promise<ResponsePayloads[WriteActions[M]] | null> {
    if (!this.authKnown) throw new Error(this.state.authError ?? 'Đang kiểm tra phiên đăng nhập. Vui lòng chờ một chút.')
    if (this.state.busy || this.auth.status !== 'authenticated') return null
    const identity = this.identity
    this.publish({ busy: true })
    try {
      const call = this.api[method] as (input: RequestPayloads[WriteActions[M]]) => Promise<IpcResult<ResponsePayloads[WriteActions[M]]>>
      const result = await call(input).catch(() => { throw new Error('Không thể liên lạc với ứng dụng. Hãy kiểm tra phòng trước khi thử lại.') })
      if (identity !== this.identity) return null
      if (!result.ok) {
        if (result.error.code === 'OUTCOME_UNKNOWN') this.publish({ notice: result.error.message })
        if (result.error.code === 'ROOM_NOT_WAITING' || result.error.code === 'ROOM_NOT_STARTED') { this.refreshList(); this.refreshRoom() }
        throw Object.assign(new Error(result.error.message), { code: result.error.code })
      }
      if (method === 'joinRoom' || method === 'createRoom') this.access.confirm((result.data as ResponsePayloads['JOIN_ROOM']).room.exam_id, true)
      if (method === 'leaveRoom') this.access.confirm((input as RequestPayloads['LEAVE_ROOM']).exam_id, false)
      this.refreshList(); this.refreshRoom()
      return result.data
    } catch (error) {
      if (identity !== this.identity) return null
      throw error
    } finally { this.publish({ busy: false }) }
  }
}
