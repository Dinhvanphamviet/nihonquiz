import { createContext, useContext, useMemo, useState, type ReactNode } from 'react'
import { AuthProvider } from '@/features/auth/hooks/useAuth'
import { useConnectionStatus } from '@/hooks/useConnectionStatus'
import { ConnectionDialog } from '@/components/layout/connectionDialog'
import { createLiveExamAdapter } from '@/features/exam/model/liveAdapter'
import { ExamUiProvider } from '@/features/exam/model/gateway'
import { Toaster } from '@/components/ui/sonner'
import { RoomsProvider } from '@/features/rooms/hooks/useRooms'

function useConnectionController() {
  const value = useConnectionStatus()
  const [settingsOpen, setSettingsOpen] = useState(false)
  return { ...value, settingsOpen, setSettingsOpen, openConnectionSettings: () => setSettingsOpen(true) }
}
const ConnectionContext = createContext<ReturnType<typeof useConnectionController> | null>(null)

export function useConnection() {
  const value = useContext(ConnectionContext)
  if (!value) throw new Error('AppProviders is required')
  return value
}

export function AppProviders({ children }: { children: ReactNode }) {
  const connection = useConnectionController()
  const liveAdapter = useMemo(() => typeof window.desktop.getExam === 'function'
    ? createLiveExamAdapter(window.desktop) : undefined, [])
  return <ConnectionContext.Provider value={connection}>
    <AuthProvider><ExamUiProvider liveAdapter={liveAdapter}><RoomsProvider>{children}</RoomsProvider><ConnectionDialog /><Toaster theme="light" position="bottom-right" richColors closeButton /></ExamUiProvider></AuthProvider>
  </ConnectionContext.Provider>
}
