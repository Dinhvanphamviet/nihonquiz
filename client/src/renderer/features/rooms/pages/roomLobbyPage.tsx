import { useCallback, useEffect, useState } from 'react'
import { Link, useNavigate, useParams } from 'react-router'
import { ArrowLeft, Copy, Crown, RefreshCw, UsersRound } from 'lucide-react'
import { toast } from 'sonner'
import { PageHeader } from '@/components/layout/pageHeader'
import { PageSkeleton } from '@/components/layout/pageSkeleton'
import { Button } from '@/components/ui/button'
import { Dialog, DialogContent, DialogHeader, DialogTitle, DialogDescription, DialogFooter } from '@/components/ui/dialog'
import { useAuth } from '@/features/auth/hooks/useAuth'
import { useRoom, useRooms, useRoomsState, useRoomPageMounted } from '../hooks/useRooms'
import { RoomError, RoomFeedback } from '../components/roomFeedback'
import { RoomStatusBadge } from '../components/roomStatusBadge'
import { RoomPagination } from '../components/roomPagination'
import { JoinRoomDialog } from '../components/joinRoomDialog'
import { typeNames } from '../model/config'
import { unwrap } from '../model/store'
import { allPages } from '../model/catalog'
import type { QuestionTypeCode } from '@shared/models'

export function RoomLobbyPage() {
  const { examId } = useParams(), navigate = useNavigate(), store = useRooms(), state = useRoom()
  const { state: auth } = useAuth(), { busy } = useRoomsState()
  const mounted = useRoomPageMounted()
  const [confirm, setConfirm] = useState<'start' | 'close' | 'leave' | null>(null)
  const [error, setError] = useState<string | null>(null), [joinOpen, setJoinOpen] = useState(false)
  const id = Number(examId), validId = /^\d+$/.test(examId ?? '') && Number.isSafeInteger(id) && id > 0
  const [entryRequest, setEntryRequest] = useState<{ examId: number; userId: number } | null>(null)
  const userId = auth.user?.id
  useEffect(() => {
    setEntryRequest(null); setError(null); setConfirm(null)
    store.showRoom(validId ? id : null)
    return () => store.showRoom(null)
  }, [store, validId, id, userId])

  const requestEntry = useCallback(() => {
    if (!validId || auth.status !== 'authenticated' || userId === undefined || !store.isCurrentRoom(id)) return
    setEntryRequest(previous => previous?.examId === id && previous.userId === userId
      ? previous : { examId: id, userId })
  }, [store, validId, id, auth.status, userId])

  useEffect(() => {
    if (!validId || auth.status !== 'authenticated') return
    return store.api.onExamStarted(event => {
      if (event.exam_id === id) requestEntry()
    })
  }, [store, validId, id, auth.status, requestEntry])

  useEffect(() => {
    if (!validId || auth.status !== 'authenticated' || !entryRequest
      || entryRequest.examId !== id || entryRequest.userId !== userId) return
    let active = true
    void unwrap(store.api.getExam({ exam_id: id })).then(({ exam }) => {
      if (!active || !store.isCurrentRoom(id) || exam.exam_id !== id || exam.mode !== 'room') return
      if (exam.result || exam.attempt.submitted_at !== null)
        navigate(`/app/rooms/${id}/result`, { replace: true })
      else if (exam.status === 'running')
        navigate(`/app/rooms/${id}/exam`, { replace: true })
    }).catch(error => {
      if (active && store.isCurrentRoom(id))
        setError(error instanceof Error ? error.message : 'Không thể vào bài thi. Vui lòng thử lại.')
    })
    return () => { active = false }
  }, [store, validId, id, auth.status, userId, entryRequest, navigate])
  const data = state.data, room = data?.details.room, config = data?.details.config, members = data?.members
  const self = members?.items.find(member => member.user_id === userId)
  const [personalAttempt, setPersonalAttempt] = useState<{ examId: number; userId: number; submitted: boolean } | null>(null)
  const submitted = self?.submitted_at != null || (personalAttempt?.examId === id && personalAttempt.userId === userId && personalAttempt.submitted)
  useEffect(() => {
    if (room?.status !== 'running' || userId === undefined || auth.status !== 'authenticated') return
    let active = true
    // Người đang dùng ứng dụng có thể nằm ngoài trang thành viên đang hiển thị.
    if (!self) void unwrap(store.api.getExam({ exam_id: id })).then(({ exam }) => {
      if (active && store.isCurrentRoom(id)) setPersonalAttempt({ examId: id, userId, submitted: exam.attempt.submitted_at !== null })
    }).catch(() => {})
    const off = store.api.onAttemptSubmitted(({ result }) => {
      if (active && result.exam_id === id && result.user_id === userId)
        setPersonalAttempt({ examId: id, userId, submitted: true })
    })
    return () => { active = false; off() }
  }, [store, room, self, id, userId, auth.status])
  const [topicName, setTopicName] = useState<string | null>(null)
  const [units, setUnits] = useState<Partial<Record<QuestionTypeCode, string>>>({})
  useEffect(() => {
    let alive = true
    setTopicName(null); setUnits({})
    if (config?.topic_id !== null && config?.topic_id !== undefined) {
      void allPages(offset => unwrap(store.api.listTopics({ offset, limit: 100 })), () => alive)
        .then(topics => { if (alive) setTopicName(topics.find(topic => topic.id === config.topic_id)?.name ?? null) }).catch(() => {})
    }
    if (config?.selection_mode === 'by_type') {
      void allPages(offset => unwrap(store.api.listQuestionTypes({ jlpt_level: config.jlpt_level, topic_id: config.topic_id, offset, limit: 100 })), () => alive)
        .then(types => { if (alive) setUnits(Object.fromEntries(types.map(type => [type.question_type, type.selection_unit === 'group' ? 'nhóm' : 'câu']))) }).catch(() => {})
    }
    return () => { alive = false }
  }, [config, store])
  const owner = room?.owner_id === auth.user?.id
  const disabled = busy || state.loading || state.stale
  return <>
    <PageHeader title={room ? `Phòng ${room.room_code}` : 'Phòng thi'} compact badge={room && <RoomStatusBadge status={room.status} />} actions={<>
      <Button variant="ghost" disabled={state.loading} onClick={() => store.refreshRoom()}><RefreshCw className="size-4" />Tải lại</Button>
      <Button variant="outline" asChild><Link to="/app/rooms"><ArrowLeft className="size-4" />Danh sách phòng</Link></Button>
    </>} />
    <RoomFeedback /><RoomError message={!validId ? 'Địa chỉ phòng thi không hợp lệ.' : state.error} retry={validId ? () => store.refreshRoom() : undefined} />
    {state.loading && !room && <div className="mt-6"><PageSkeleton layout="room" header={false} label="Đang tải phòng thi" /></div>}
    {state.error && !room && <Button variant="outline" onClick={() => setJoinOpen(true)}>Tham gia bằng mã phòng</Button>}
    {room && config && members && <>
      <div className="mt-5 flex flex-wrap items-center gap-3 text-sm"><span className="text-muted-foreground">Mã tham gia</span><span className="select-all font-mono text-base font-bold tracking-wider">{room.room_code}</span>
        <Button size="sm" variant="ghost" onClick={() => void navigator.clipboard.writeText(room.room_code).then(() => toast.success('Đã sao chép mã phòng'), () => toast.error('Không thể sao chép. Bạn có thể chọn mã phòng để sao chép thủ công.'))}><Copy className="size-4" />Sao chép</Button>
      </div>
      <div className="mt-6 grid min-w-0 items-stretch gap-5 lg:grid-cols-[minmax(0,35fr)_minmax(0,65fr)]">
        <section className="flex min-h-96 min-w-0 flex-col overflow-hidden rounded-2xl border border-[#dfdbd4] bg-white">
          <div className="flex items-center gap-3 border-b px-6 py-5"><UsersRound className="size-5 text-primary" /><h3 className="text-lg font-bold">Thành viên ({room.member_count})</h3></div>
          <ul className="max-h-[55vh] flex-1 divide-y overflow-y-auto px-6" aria-label="Danh sách thành viên">{members.items.map(member => <li className="flex min-h-14 items-center justify-between gap-3 py-3 text-sm" key={member.user_id}>
            <span className="min-w-0 break-words font-semibold">{member.display_name}{member.user_id === auth.user?.id && <span className="ml-2 text-xs font-normal text-muted-foreground">(Bạn)</span>}</span>
            <span className="flex shrink-0 items-center gap-2">
              {member.submitted_at !== null && <span className="text-xs font-semibold text-primary">Đã nộp</span>}
              {member.is_owner && <span className="flex items-center gap-1 text-xs text-primary"><Crown className="size-4" />Chủ phòng</span>}
            </span>
          </li>)}</ul>
          <div className="border-t px-3 pb-4"><RoomPagination label="Phân trang thành viên" offset={members.offset} limit={members.limit} hasMore={members.has_more} disabled={disabled} onPage={offset => store.memberPage(offset)} /></div>
        </section>
        <section className="flex min-w-0 flex-col rounded-2xl border border-[#dfdbd4] bg-white">
          <div className="p-6"><h3 className="text-lg font-bold">Cấu hình bài thi</h3><dl className="mt-4 grid grid-cols-2 gap-3 sm:grid-cols-3">{[
            ['Trình độ', room.jlpt_level ?? 'Tất cả trình độ'],
            ['Thời lượng', `${room.duration_seconds / 60} phút`], ['Số câu', room.question_count === null ? 'Xác định khi bắt đầu' : `${room.question_count} câu`],
            ['Cách chọn', room.selection_mode === 'by_type' ? 'Theo dạng câu hỏi' : 'Theo độ khó'], ['Chủ đề', config.topic_id === null ? 'Tất cả chủ đề' : topicName ?? `Chủ đề số ${config.topic_id}`],
          ].map(([label, value]) => <div key={label} className="min-w-0 rounded-lg bg-[#f8f6f2] p-3"><dt className="text-xs text-muted-foreground">{label}</dt><dd className="mt-1 break-words text-sm font-semibold">{value}</dd></div>)}</dl>
            <ul className="mt-4 space-y-2 text-sm text-muted-foreground">{config.selection_mode === 'total'
              ? Object.entries(config.difficulty_quotas).filter(([, quantity]) => quantity > 0).map(([difficulty, quantity]) => <li key={difficulty}>Độ khó {difficulty}: {quantity} câu</li>)
              : config.type_quotas.map(row => <li key={`${row.question_type}:${row.difficulty}`}>{typeNames[row.question_type]} · {row.difficulty === null ? 'Độ khó bất kỳ' : `Độ khó ${row.difficulty}`}: {row.quantity} {units[row.question_type] ?? 'đơn vị'}</li>)}</ul>
          </div>
          <div className="border-t p-6 text-sm text-muted-foreground"><h3 className="mb-3 font-bold text-foreground">Lưu ý trước khi thi</h3><ul className="list-disc space-y-2 pl-5"><li>Chủ phòng bắt đầu bài thi cho cả phòng.</li><li>Không thể tham gia mới sau khi bài thi bắt đầu.</li><li>Rời màn hình hoặc mất kết nối không đồng nghĩa với rời phòng.</li></ul></div>
          <div className="mt-auto flex flex-wrap items-center justify-between gap-4 rounded-b-2xl border-t bg-[#fcfbf8] px-6 py-4">
            <p role="status" className="text-sm font-semibold">{room.status === 'waiting' ? owner ? 'Phòng đã sẵn sàng để bắt đầu.' : 'Đang chờ chủ phòng bắt đầu bài thi.' : room.status === 'running' ? 'Bài thi đang diễn ra.' : 'Phòng thi đã kết thúc.'}</p>
            <div className="flex gap-3">
              {room.status === 'waiting' && owner && <Button disabled={disabled} onClick={() => setConfirm('start')}>Bắt đầu thi</Button>}
              {room.status === 'waiting' && !owner && <Button variant="outline" disabled={disabled} onClick={() => setConfirm('leave')}>Rời phòng</Button>}
              {room.status === 'running' && <Button asChild><Link to={`/app/rooms/${id}/${submitted ? 'result' : 'exam'}`}>{submitted ? 'Xem kết quả' : 'Vào làm bài'}</Link></Button>}
              {room.status === 'finished' && <Button asChild><Link to={`/app/rooms/${id}/results`}>Kết quả phòng</Link></Button>}
              {room.status === 'running' && owner && <Button variant="outline" disabled={disabled} onClick={() => setConfirm('close')}>Kết thúc phòng</Button>}
            </div>
          </div>
        </section>
      </div>
      <RoomError message={error} />
    </>}
    <Dialog open={confirm !== null} onOpenChange={open => { if (!open && !busy) setConfirm(null) }}><DialogContent>
      <DialogHeader><DialogTitle>{confirm === 'start' ? 'Bắt đầu bài thi?' : confirm === 'close' ? 'Kết thúc phòng thi?' : 'Rời phòng thi?'}</DialogTitle><DialogDescription>{confirm === 'start' ? 'Tất cả thành viên sẽ bắt đầu tính giờ. Người mới sẽ không thể tham gia.' : confirm === 'close' ? 'Bài làm của các thành viên sẽ được chốt. Bạn không thể mở lại phòng.' : 'Bạn sẽ được đưa về danh sách phòng. Bạn có thể tham gia lại khi phòng vẫn đang chờ.'}</DialogDescription></DialogHeader>
      <DialogFooter><Button variant="outline" disabled={busy} onClick={() => setConfirm(null)}>Hủy</Button><Button disabled={busy || !room || disabled} onClick={async () => {
        const action = confirm; setError(null)
        try {
          const result = action === 'start' ? await store.write('startRoom', { exam_id: id }) : action === 'close' ? await store.write('closeRoom', { exam_id: id }) : await store.write('leaveRoom', { exam_id: id })
          if (result && mounted.current && store.isCurrentRoom(id)) {
            setConfirm(null)
            if (action === 'leave') navigate('/app/rooms', { replace: true })
            if (action === 'start') requestEntry()
          }
        } catch (error) { if (mounted.current && store.isCurrentRoom(id)) { setConfirm(null); setError(error instanceof Error ? error.message : 'Không thể hoàn tất thao tác.') } }
      }}>{busy ? 'Đang xử lý…' : 'Xác nhận'}</Button></DialogFooter>
    </DialogContent></Dialog>
    <JoinRoomDialog open={joinOpen} onOpenChange={setJoinOpen} />
  </>
}
