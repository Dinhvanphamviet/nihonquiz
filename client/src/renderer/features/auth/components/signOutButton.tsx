import { LogOut, LoaderCircle } from 'lucide-react'
import { Button } from '@/components/ui/button'
import { useAuth } from '../hooks/useAuth'

export function SignOutButton() {
  const auth = useAuth()
  return <Button variant="ghost" type="button" disabled={auth.pending} onClick={() => { void auth.logout() }}
    className="flex h-10 w-full justify-start gap-2.5 rounded-lg px-3 text-sm font-semibold text-[#96383b] hover:bg-[#f3e7e5]">
    {auth.pending ? <LoaderCircle className="size-4 animate-spin" /> : <LogOut className="size-4" />}Đăng xuất
  </Button>
}
