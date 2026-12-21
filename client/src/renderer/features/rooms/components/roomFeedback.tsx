import { useRooms, useRoomsState } from '../hooks/useRooms'
import { Button } from '@/components/ui/button'
export function RoomFeedback() {
  const store = useRooms(), { notice, authError, authLoading } = useRoomsState()
  return <>
    <RoomError message={authError} retry={() => store.retryAuth()} />
    {authLoading && <p role="status" className="my-4 text-sm text-muted-foreground">Đang kiểm tra phiên đăng nhập…</p>}
    {notice && <div role="alert" className="my-4 rounded-xl border border-amber-300 bg-amber-50 p-4 text-sm text-amber-950">
    <p>{notice}</p><p className="mt-1">Nếu vừa tạo phòng, hãy kiểm tra danh sách và tìm phòng do bạn làm chủ trước khi tạo thêm.</p>
    <Button className="mt-2" size="sm" variant="outline" onClick={() => { store.refreshList(); store.refreshRoom(); store.clearNotice() }}>Đã hiểu và tải lại</Button>
  </div>}
  </>
}
export function RoomError({ message, retry }: { message: string | null; retry?: () => void }) {
  return message ? <div role="alert" className="my-4 rounded-xl border border-[#e0cbc8] bg-[#fffafa] p-4 text-sm text-[#91363a]">
    {message}{retry && <Button variant="outline" size="sm" className="ml-3" onClick={retry}>Thử lại</Button>}
  </div> : null
}
