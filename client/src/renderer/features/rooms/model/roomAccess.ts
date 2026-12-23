import type { DesktopAPI } from '@shared/desktop'
import type { RoomSummary } from '@shared/models'

export type RoomAccessState = 'checking' | 'member' | 'nonmember' | 'unavailable'

export class RoomAccess {
  private state: Readonly<Record<number, RoomAccessState>> = {}
  private rooms: readonly RoomSummary[] | null = null
  private userId: number | null = null
  private revision = 0
  private pending = false
  private readonly listeners = new Set<() => void>()
  private readonly confirmations = new Map<number, number>()
  constructor(private readonly api: Pick<DesktopAPI, 'getRoom'>) {}
  snapshot = () => this.state
  subscribe = (listener: () => void): (() => void) => { this.listeners.add(listener); return () => { this.listeners.delete(listener) } }
  private publish(state: Readonly<Record<number, RoomAccessState>>): void {
    this.state = state; this.listeners.forEach(listener => listener())
  }
  setRooms(rooms: readonly RoomSummary[] | null, userId: number | null): void {
    if (this.rooms === rooms && this.userId === userId) return
    this.rooms = rooms; this.userId = userId; ++this.revision
    this.confirmations.clear()
    this.publish(Object.fromEntries((rooms ?? []).map(room => [room.exam_id, room.owner_id === userId ? 'member' : 'checking'])))
    this.schedule()
  }
  confirm(examId: number, member: boolean): void {
    if (!(examId in this.state)) return
    this.confirmations.set(examId, (this.confirmations.get(examId) ?? 0) + 1)
    this.publish({ ...this.state, [examId]: member ? 'member' : 'nonmember' })
  }
  retry(): void {
    const rooms = this.rooms, userId = this.userId
    this.setRooms(null, null); this.setRooms(rooms, userId)
  }
  private schedule(): void {
    if (!this.pending && this.rooms && this.userId !== null
      && Object.values(this.state).includes('checking')) void this.load()
  }
  private async load(): Promise<void> {
    const revision = this.revision, rooms = this.rooms!
    this.pending = true
    try {
      for (const room of rooms) {
        if (revision !== this.revision) break
        if (this.state[room.exam_id] !== 'checking') continue
        const confirmation = this.confirmations.get(room.exam_id)
        let access: RoomAccessState = 'unavailable'
        let interrupted = false
        try {
          const result = await this.api.getRoom({ exam_id: room.exam_id })
          // GET_ROOM chỉ dành cho thành viên. Chỉ khi server trả lỗi từ chối quyền mới xác định người dùng chưa vào phòng.
          access = result.ok ? 'member' : result.error.code === 'FORBIDDEN' ? 'nonmember' : 'unavailable'
          interrupted = !result.ok && !['FORBIDDEN', 'ROOM_NOT_FOUND'].includes(result.error.code)
        } catch { interrupted = true }
        if (revision !== this.revision) break
        if (confirmation === this.confirmations.get(room.exam_id)) this.publish({ ...this.state, [room.exam_id]: access })
        if (interrupted) {
          this.publish(Object.fromEntries(Object.entries(this.state).map(([id, state]) => [id, state === 'checking' ? 'unavailable' : state])))
          break
        }
      }
    } finally { this.pending = false; this.schedule() }
  }
}

export function roomAction(room: RoomSummary, owner: boolean, access?: RoomAccessState) {
  if (owner || access === 'member') return { kind: 'open', label: room.status === 'finished' ? 'Xem phòng'
    : owner && room.status === 'waiting' ? 'Mở phòng' : 'Vào phòng' } as const
  if (access === 'nonmember') return room.status === 'waiting'
    ? { kind: 'join', label: 'Tham gia' } as const
    : { kind: 'none', label: room.status === 'running' ? 'Đã bắt đầu' : 'Đã kết thúc' } as const
  return access === 'unavailable' ? { kind: 'retry', label: 'Thử lại' } as const
    : { kind: 'none', label: 'Đang kiểm tra…' } as const
}
