import { useEffect, useRef, useState } from 'react'
import type { ConnectionStatus } from '@shared/ipc'

export function useConnectionStatus() {
  const [status, setStatus] = useState<ConnectionStatus>({ state: 'disconnected', message: null })
  const [loading, setLoading] = useState(true)
  const [pending, setPending] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const action = useRef(0)
  const statusRevision = useRef(0)
  const mounted = useRef(false)

  useEffect(() => {
    mounted.current = true
    let active = true
    const initialRevision = statusRevision.current
    const unsubscribe = window.desktop.onConnectionStatus(next => {
      if (!active) return
      ++statusRevision.current
      setStatus(next)
      setLoading(false)
      setError(null)
    })
    void window.desktop.getConnectionStatus().then(initial => {
      if (active && statusRevision.current === initialRevision) { setStatus(initial); setLoading(false) }
    }, () => {
      if (active && statusRevision.current === initialRevision) {
        setError('Không thể đọc trạng thái kết nối. Hãy mở lại ứng dụng.')
        setLoading(false)
      }
    })
    return () => { active = false; mounted.current = false; ++action.current; unsubscribe() }
  }, [])

  const run = async (method: 'connect' | 'disconnect'): Promise<void> => {
    const current = ++action.current
    const revision = statusRevision.current
    setPending(true)
    setError(null)
    try {
      const result = await window.desktop[method]()
      if (!mounted.current || current !== action.current || revision !== statusRevision.current) return
      if (result.ok) {
        ++statusRevision.current
        setStatus(result.data)
        setLoading(false)
        setError(null)
      } else setError(result.error.message)
    } catch {
      if (mounted.current && current === action.current && revision === statusRevision.current) {
        setError('Không thể thực hiện thao tác kết nối. Hãy thử lại.')
      }
    } finally {
      if (mounted.current && current === action.current) setPending(false)
    }
  }

  return { status, loading, pending, error, connect: () => run('connect'), disconnect: () => run('disconnect') }
}
