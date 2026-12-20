import { useEffect, useState } from 'react'
import { useNavigate } from 'react-router'
import { Dialog, DialogContent, DialogTitle, DialogDescription, DialogHeader } from '@/components/ui/dialog'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { Button } from '@/components/ui/button'
import { useRooms, useRoomsState, useRoomPageMounted } from '../hooks/useRooms'
import { RoomError } from './roomFeedback'
export function JoinRoomDialog({ open, onOpenChange }: { open: boolean; onOpenChange: (open: boolean) => void }) {
  const [code, setCode] = useState(''), [error, setError] = useState<string | null>(null)
  const store = useRooms(), { busy } = useRoomsState(), navigate = useNavigate()
  const mounted = useRoomPageMounted()
  useEffect(() => { if (open) { setCode(''); setError(null) } }, [open])
  return <Dialog open={open} onOpenChange={value => { if (!busy) onOpenChange(value) }}><DialogContent>
    <DialogHeader><DialogTitle>Tham gia phòng thi</DialogTitle><DialogDescription>Nhập mã do chủ phòng chia sẻ. Bạn chỉ có thể tham gia khi phòng đang chờ.</DialogDescription></DialogHeader>
    <form onSubmit={async event => {
      event.preventDefault(); setError(null)
      if (!code.trim()) { setError('Vui lòng nhập mã phòng.'); return }
      try {
        const result = await store.write('joinRoom', { room_code: code.trim().toUpperCase() })
        if (result && mounted.current) { onOpenChange(false); navigate(`/app/rooms/${result.room.exam_id}`) }
      } catch (error) { if (mounted.current) setError(error instanceof Error ? error.message : 'Không thể tham gia phòng. Vui lòng thử lại.') }
    }}>
      <Label htmlFor="join-code">Mã phòng</Label><Input id="join-code" className="mt-2 font-mono uppercase" autoComplete="off" value={code} onChange={event => setCode(event.target.value)} disabled={busy} />
      <RoomError message={error} /><div className="mt-5 flex justify-end gap-3"><Button type="button" variant="outline" disabled={busy} onClick={() => onOpenChange(false)}>Hủy</Button><Button type="submit" disabled={busy}>{busy ? 'Đang tham gia…' : 'Tham gia'}</Button></div>
    </form>
  </DialogContent></Dialog>
}
