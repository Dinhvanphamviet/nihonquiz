import { useAuth } from '@/features/auth/hooks/useAuth'
import { Button } from '@/components/ui/button'

export function AuthNotice() {
  const auth = useAuth()
  const restoring = auth.state.status === 'restoring'
  if (!auth.error && !restoring) return null
  return <div className="border-b border-[#e3dfd8] bg-[#fcfbf8] px-6 py-2 text-sm text-[#746f69]">
    {restoring && <p role="status">Đang đăng nhập lại…</p>}
    {auth.state.status === 'restoring' && <Button size="sm" variant="link" disabled={auth.pending} onClick={() => { void auth.logout() }}>Hủy và đăng xuất</Button>}
    {auth.error && <div role="alert" className="flex flex-wrap items-center gap-2 text-[#963f3f]">
      <span>{auth.error}</span>
      <Button size="sm" variant="link" onClick={() => { void auth.refresh() }}>Thử lại</Button>
    </div>}
  </div>
}
