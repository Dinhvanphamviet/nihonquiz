import { useState } from 'react'
import { Navigate, Outlet } from 'react-router'
import { useAuth } from '@/features/auth/hooks/useAuth'
import { useConnection } from '@/app/providers'
import { AccountInfoDialog } from '@/features/account/components/accountInfoDialog'
import { AppHeader } from './appHeader'
import { Sidebar } from './sidebar'
import { AppContent } from './appContent'
import { AuthNotice } from './authNotice'

export function AppLayout() {
  const auth = useAuth(), { openConnectionSettings } = useConnection()
  const [accountOpen, setAccountOpen] = useState(false)
  if (auth.loading || auth.state.status === 'restoring') return <div className="flex h-dvh flex-col bg-background"><AuthNotice /></div>
  if (auth.state.status !== 'authenticated' || !auth.state.user) return <Navigate to="/login" replace />
  return <div data-slot="app-layout" className="flex h-dvh min-h-0 min-w-0 overflow-hidden bg-[#f7f5f1] text-[#292725]">
    <Sidebar onOpenConnection={openConnectionSettings} />
    <div className="flex min-w-0 flex-1 flex-col">
      <AppHeader user={auth.state.user} onOpenAccount={() => setAccountOpen(true)} />
      <AuthNotice />
      <AppContent><Outlet /></AppContent>
    </div>
    <AccountInfoDialog key={auth.state.user.id} user={auth.state.user} open={accountOpen} onOpenChange={setAccountOpen} />
  </div>
}
