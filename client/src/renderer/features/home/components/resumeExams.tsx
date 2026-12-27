import { useEffect, useRef, useState } from 'react'
import { toast } from 'sonner'
import { useNavigate } from 'react-router'
import { Button } from '@/components/ui/button'
import { Skeleton } from '@/components/ui/skeleton'
import { useConnection } from '@/app/providers'
import { allPages } from '@/features/rooms/model/catalog'
import { unwrap } from '@/features/rooms/model/store'
import type { MyExamSummary, Result } from '@shared/models'

export function ResumeExams({ userId }: { userId: number }) {
  const navigate = useNavigate()
  const { status } = useConnection()
  const connected = status.state === 'connected'
  const [active, setActive] = useState<MyExamSummary[]>([])
  const [latest, setLatest] = useState<Result | null>(null)
  const [loading, setLoading] = useState(true)
  const [opening, setOpening] = useState<number | null>(null)
  const [error, setError] = useState('')
  const [retry, setRetry] = useState(0)
  const scope = useRef(0)
  const openingRef = useRef(false)

  useEffect(() => {
    const ticket = ++scope.current
    const alive = () => ticket === scope.current
    setActive([]); setLatest(null); setError(''); setOpening(null)
    openingRef.current = false
    setLoading(connected)
    if (connected) {
      void Promise.all([
        allPages(offset => unwrap(window.desktop.listMyExams({ status: 'running', offset, limit: 100 })), alive),
        unwrap(window.desktop.getHistory({ offset: 0, limit: 1 })),
      ]).then(([items, history]) => {
        if (!alive()) return
        setActive(items.filter(item => item.submitted_at === null))
        setLatest(history.items[0] ?? null)
      }).catch(error => {
        if (alive()) setError(error instanceof Error ? error.message : 'Không thể tải danh sách bài thi.')
      }).finally(() => { if (alive()) setLoading(false) })
    }
    return () => { scope.current++ }
  }, [userId, connected, retry])

  async function open(id: number) {
    if (!connected || openingRef.current) return
    openingRef.current = true
    const ticket = scope.current
    setOpening(id)
    setError('')
    try {
      // Lượt thi có thể đã nộp hoặc đã đóng sau khi danh sách được tải.
      const { exam } = await unwrap(window.desktop.getExam({ exam_id: id }))
      if (ticket !== scope.current) return
      if (exam.exam_id !== id) throw new Error('Không tìm thấy bài thi cần mở.')
      const base = `/app/${exam.mode === 'room' ? 'rooms' : 'practice'}/${id}`
      if (exam.result || exam.attempt.submitted_at !== null) navigate(`${base}/result`)
      else if (exam.status === 'running') navigate(`${base}/exam`)
      else if (exam.mode === 'room' && exam.status === 'waiting') navigate(base)
      else throw new Error('Bài thi này chưa có kết quả để mở.')
    } catch (error) {
      if (ticket === scope.current) toast.error(error instanceof Error ? error.message : 'Không thể mở bài thi.')
    } finally {
      if (ticket === scope.current) { openingRef.current = false; setOpening(null) }
    }
  }

  if (!connected) return null
  return (
    <section aria-labelledby="resume-exams" className="mt-6 rounded-2xl border border-[#d9d5ce] bg-white p-5">
      <h2 id="resume-exams" className="text-lg font-semibold">Tiếp tục bài đang làm</h2>
      {loading && <div role="status" aria-label="Đang tải bài thi từ máy chủ" className="mt-3 space-y-3">{[0,1].map(index=><Skeleton key={index} className="h-12 w-full" />)}</div>}
      {error && <div role="alert" className="mt-2 flex flex-wrap items-center gap-2 text-sm">
        <p>{error}</p>
        <Button variant="outline" size="sm" onClick={() => setRetry(value => value + 1)}>Tải lại danh sách</Button>
      </div>}
      {!loading && !error && active.length === 0 &&
        <p className="mt-2 text-sm text-muted-foreground">Bạn chưa có bài nào đang làm.</p>}
      {active.length > 0 && <ul className="mt-2 divide-y">{active.map(exam => (
        <li key={exam.exam_id} className="flex flex-wrap items-center justify-between gap-2 py-2">
          <span>{exam.mode === 'room' ? `Phòng ${exam.room_code}` : `Bài luyện tập #${exam.exam_id}`}</span>
          <Button size="sm" disabled={opening !== null} onClick={() => void open(exam.exam_id)}>
            {opening === exam.exam_id ? 'Đang mở…' : 'Tiếp tục làm bài'}
          </Button>
        </li>
      ))}</ul>}
      {latest && <div className="mt-3 flex flex-wrap items-center justify-between gap-2">
        <span className="text-sm">Bài đã nộp gần nhất · {latest.room_code ? `Phòng ${latest.room_code}` : `Luyện tập #${latest.exam_id}`}</span>
        <Button variant="outline" size="sm" disabled={opening !== null} onClick={() => void open(latest.exam_id)}>
          {opening === latest.exam_id ? 'Đang mở…' : 'Xem kết quả'}
        </Button>
      </div>}
    </section>
  )
}
