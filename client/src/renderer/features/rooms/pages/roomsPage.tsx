import { useEffect, useLayoutEffect, useRef, useState } from 'react'
import { Link, useNavigate } from 'react-router'
import { Plus, RefreshCw, Search } from 'lucide-react'
import type { Page, RoomSummary } from '@shared/models'
import { PageHeader } from '@/components/layout/pageHeader'
import { Button } from '@/components/ui/button'
import { Tabs, TabsList, TabsTrigger } from '@/components/ui/tabs'
import { RoomCard } from '../components/roomCard'
import { RoomPagination } from '../components/roomPagination'
import { RoomError, RoomFeedback } from '../components/roomFeedback'
import { JoinRoomDialog } from '../components/joinRoomDialog'
import { useRoomList, useRoomAccess, useRooms, useRoomsState, useRoomPageMounted } from '../hooks/useRooms'
import { roomAction } from '../model/roomAccess'
import { useAuth } from '@/features/auth/hooks/useAuth'

export function RoomsPage() {
  const store = useRooms(), state = useRoomList(), navigate = useNavigate()
  const { busy, authError } = useRoomsState(), { state: auth } = useAuth(), mounted = useRoomPageMounted()
  const access = useRoomAccess()
  const [joinOpen, setJoinOpen] = useState(false), [filter, setFilter] = useState(() => store.getFilter())
  const [error, setError] = useState<string | null>(null)
  useEffect(() => { store.showList(true); return () => store.showList(false) }, [store])
  const page = state.data
  const previousPage = useRef<Page<RoomSummary> | null>(null)
  const [showLoading, setShowLoading] = useState(false)
  useLayoutEffect(() => { if (page) previousPage.current = page }, [page])
  useEffect(() => {
    if (!state.loading) { setShowLoading(false); return }
    const timer = setTimeout(() => setShowLoading(true), 150)
    return () => clearTimeout(timer)
  }, [state.loading])
  const displayPage = page ?? (state.loading && !state.error ? previousPage.current : null)
  const updating = state.loading || state.stale || !page
  return <div className="flex min-w-0 flex-1 flex-col">
    <PageHeader title="Phòng thi" compact description="Tạo phòng hoặc tham gia thi cùng mọi người." actions={<>
      <Button variant="outline" onClick={() => setJoinOpen(true)}><Search className="size-4" />Tham gia bằng mã</Button>
      <Button asChild><Link to="/app/rooms/create"><Plus className="size-4" />Tạo phòng</Link></Button>
    </>} />
    <RoomFeedback />
    <div className="mt-6 flex flex-wrap items-center justify-between gap-3 rounded-xl border border-[#dfdbd4] bg-white p-3">
      <Tabs value={filter} onValueChange={value => { setFilter(value); store.setFilter(value === 'all' ? undefined : value as RoomSummary['status']) }}>
        <TabsList>{[['all', 'Tất cả'], ['waiting', 'Đang chờ'], ['running', 'Đang thi'], ['finished', 'Đã kết thúc']].map(([value, label]) => <TabsTrigger className="transition-colors" key={value} value={value}>{label}</TabsTrigger>)}</TabsList>
      </Tabs>
      <Button size="sm" variant="ghost" disabled={state.loading} onClick={() => store.refreshList()}><RefreshCw className={`size-4 ${state.loading ? 'animate-spin' : ''}`} />Tải lại</Button>
    </div>
    <RoomError message={state.error} retry={() => store.refreshList()} />
    <RoomError message={error} />
    <p role="status" className="sr-only">{state.loading ? 'Đang tải danh sách phòng…' : state.stale ? 'Danh sách đang chờ cập nhật.' : ''}</p>
    <section aria-label="Danh sách phòng thi" aria-busy={updating} data-slot="room-results" className="relative mt-4 min-h-[180px]">
      {displayPage && <div inert={updating}>
      {displayPage.items.length > 0 && <div className="grid min-w-0 gap-4 md:grid-cols-2 xl:grid-cols-3">{displayPage.items.map(room => {
        const owner = room.owner_id === auth.user?.id, action = roomAction(room, owner, access[room.exam_id])
        return <RoomCard key={room.exam_id} room={room} action={<>
        {(owner || access[room.exam_id] === 'member') && <span className="mr-auto self-center pr-2 text-xs text-muted-foreground">{owner ? 'Bạn là chủ phòng' : 'Đã tham gia'}</span>}
        <Button disabled={busy || updating || action.kind === 'none'} onClick={async () => {
        setError(null)
        if (action.kind === 'retry') { store.access.retry(); return }
        if (action.kind === 'open') { navigate(`/app/rooms/${room.exam_id}`); return }
        if (action.kind !== 'join') return
        try {
          const result = await store.write('joinRoom', { room_code: room.room_code })
          if (result && mounted.current) navigate(`/app/rooms/${result.room.exam_id}`)
        } catch (error) { if (mounted.current) setError(error instanceof Error ? error.message : 'Không thể tham gia phòng.') }
      }}>{action.label}</Button></>} />
      })}</div>}
      {displayPage.items.length === 0 && <div className="flex min-h-[180px] items-center justify-center rounded-xl border bg-white p-12 text-center text-muted-foreground">Chưa có phòng phù hợp. Bạn có thể tạo phòng mới hoặc đổi bộ lọc.</div>}
      </div>}
      {!displayPage && !state.error && !authError && <div aria-hidden="true" className="flex min-h-[180px] items-center justify-center rounded-xl border bg-white"><span className="h-4 w-48 animate-pulse rounded bg-muted motion-reduce:animate-none" /></div>}
      {showLoading && state.loading && displayPage && <div aria-hidden="true" className="absolute inset-0 flex items-center justify-center rounded-xl bg-white/70 text-sm text-muted-foreground">Đang tải danh sách phòng…</div>}
    </section>
    <div className="mt-auto pt-6 pb-2">{displayPage ? <RoomPagination offset={displayPage.offset} limit={displayPage.limit} hasMore={displayPage.has_more} disabled={updating} onPage={offset => store.page(offset)} /> : <div aria-hidden="true" className="mt-6 h-9" />}</div>
    <JoinRoomDialog open={joinOpen} onOpenChange={setJoinOpen} />
  </div>
}
