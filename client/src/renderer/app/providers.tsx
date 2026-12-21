import { createContext, useContext, useState, type ReactNode } from 'react'
import { AuthProvider } from '@/features/auth/hooks/useAuth'
import { useConnectionStatus } from '@/hooks/useConnectionStatus'
import { ConnectionDialog } from '@/components/layout/connectionDialog'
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
  return <ConnectionContext.Provider value={connection}>
    <AuthProvider><ExamUiProvider><RoomsProvider>{children}</RoomsProvider><ConnectionDialog /><Toaster theme="light" position="bottom-right" richColors closeButton /></ExamUiProvider></AuthProvider>
  </ConnectionContext.Provider>
}
