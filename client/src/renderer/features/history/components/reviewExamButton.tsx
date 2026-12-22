import { useEffect, useState } from 'react'
import { Link } from 'react-router'
import type { Result } from '@shared/models'
import { Button } from '@/components/ui/button'

export function ReviewExamButton({ result, showUnavailableHint = true }: { result: Result; showUnavailableHint?: boolean }) {
  const [allowedId, setAllowedId] = useState<number | null>(null)
  useEffect(() => {
    setAllowedId(null)
    if (result.mode === 'practice') return
    let active = true, revision = 0
    const check = async () => {
      const request = ++revision
      try {
        const response = await window.desktop.getExam({ exam_id: result.exam_id })
        if (active && request === revision) setAllowedId(response.ok && response.data.exam.status === 'finished'
          && response.data.exam.attempt.submitted_at !== null ? result.exam_id : null)
      } catch { if (active && request === revision) setAllowedId(null) }
    }
    const off = [window.desktop.onExamClosed(event => { if (event.exam_id === result.exam_id) void check() }),
      window.desktop.onAuthState(() => { setAllowedId(null); void check() }),
      window.desktop.onConnectionStatus(status => { setAllowedId(null); if (status.state === 'connected') void check(); else ++revision })]
    void check()
    return () => { active = false; off.forEach(unsubscribe => unsubscribe()) }
  }, [result.exam_id, result.mode])
  if (result.mode === 'room' && allowedId !== result.exam_id)
    return showUnavailableHint ? <p className="text-sm text-muted-foreground">Có thể xem lại từng câu khi phòng thi kết thúc.</p> : null
  return <Button asChild><Link to={`/app/${result.mode === 'practice' ? 'practice' : 'rooms'}/${result.exam_id}/review`}>Xem lại từng câu</Link></Button>
}
