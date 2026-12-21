import { createContext, useContext, useEffect, useRef, useState, type ReactNode } from 'react'
import type { AuthState, IpcResult } from '@shared/ipc'
import type { User } from '@shared/models'
import type { RequestPayloads } from '@shared/protocol'

function useAuthController() {
  const [state, setState] = useState<AuthState>({ status: 'unauthenticated', user: null })
  const [loading, setLoading] = useState(true)
  const [pending, setPending] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const revision = useRef(0)
  const snapshot = useRef(0)
  const operation = useRef(0)
  const mounted = useRef(false)
  const busy = useRef(false)

  const refresh = async () => {
    const observed = revision.current
    const request = ++snapshot.current
    try {
      const initial = await window.desktop.getAuthState()
      if (mounted.current && snapshot.current === request && revision.current === observed) {
        ++revision.current
        setState(initial)
        setError(null)
        setLoading(false)
      }
    } catch {
      if (mounted.current && snapshot.current === request && revision.current === observed) {
        setError('Không thể kiểm tra đăng nhập. Vui lòng thử lại.')
        setLoading(false)
      }
    }
  }

  useEffect(() => {
    mounted.current = true
    let active = true
    const off = window.desktop.onAuthState(next => {
      if (!active) return
      ++revision.current
      setState(next)
      setLoading(false)
      setError(null)
    })
    void refresh()
    return () => { active = false; mounted.current = false; ++revision.current; ++operation.current; off() }
  }, [])

  const run = async <T,>(call: () => Promise<IpcResult<T>>, userFrom?: (value: T) => User,
    logout = false): Promise<IpcResult<T> | null> => {
    if (busy.current && !logout) return null
    const current = ++operation.current
    const observed = revision.current
    busy.current = true
    setPending(true)
    setError(null)
    try {
      const result = await call()
      if (!mounted.current || current !== operation.current) return null
      if (result.ok) {
        if (observed === revision.current && (userFrom || logout)) {
          ++revision.current
          setState(logout ? { status: 'unauthenticated', user: null }
            : { status: 'authenticated', user: userFrom!(result.data) })
          setLoading(false)
        }
      } else if (logout) setError(result.error.message)
      return result
    } catch {
      if (!mounted.current || current !== operation.current) return null
      const failure = { ok: false as const, error: {
        code: 'IPC_ERROR', message: 'Không thể hoàn tất yêu cầu. Vui lòng thử lại.', details: {},
      } }
      if (logout) setError(failure.error.message)
      return failure
    } finally {
      if (mounted.current && current === operation.current) { busy.current = false; setPending(false) }
    }
  }

  return {
    state, loading, pending, error, refresh, clearError: () => setError(null),
    login: (input: RequestPayloads['LOGIN']) => run(() => window.desktop.login(input), user => user),
    register: (input: RequestPayloads['REGISTER']) => run(() => window.desktop.register(input)),
    logout: () => run(() => window.desktop.logout(), undefined, true),
    getProfile: () => run(() => window.desktop.getProfile(), value => value.user),
    updateProfile: (input: RequestPayloads['UPDATE_PROFILE']) => run(() => window.desktop.updateProfile(input), value => value.user),
  }
}

const AuthContext = createContext<ReturnType<typeof useAuthController> | null>(null)

export function AuthProvider({ children }: { children: ReactNode }) {
  const value = useAuthController()
  return <AuthContext.Provider value={value}>{children}</AuthContext.Provider>
}

export function useAuth() {
  const value = useContext(AuthContext)
  if (!value) throw new Error('AuthProvider is required')
  return value
}

export { useAuthController }
