import { useEffect, useRef, useState, type FormEvent } from 'react'
import { toast } from 'sonner'
import { useAuth } from './useAuth'
import { useConnection } from '@/app/providers'
import { validateSignIn, type FieldErrors } from '../lib/validation'
import { notifyConnectionRequired } from '../lib/connectionToast'

export function useSignIn({ onSuccess }: { onSuccess: () => void }) {
  const auth = useAuth(), connection = useConnection()
  const [username, setUsername] = useState(''), [password, setPassword] = useState('')
  const [errors, setErrors] = useState<FieldErrors>({})
  const live = useRef(false), busy = useRef(false)
  useEffect(() => { live.current = true; return () => { live.current = false } }, [])
  const handleSubmit = async (event: FormEvent) => {
    event.preventDefault()
    if (busy.current || auth.pending || auth.loading || auth.state.status !== 'unauthenticated') return
    const next = validateSignIn({ username, password })
    setErrors(next)
    if (Object.keys(next).length) return
    if (connection.status.state !== 'connected') {
      notifyConnectionRequired('đăng nhập', connection.openConnectionSettings)
      return
    }
    busy.current = true
    const result = await auth.login({ username, password })
    busy.current = false
    if (!live.current) return
    setPassword('')
    if (result?.ok) onSuccess()
    else if (result) toast.error(result.error.message, connection.status.state !== 'connected'
      ? { action: { label: 'Kiểm tra kết nối', onClick: connection.openConnectionSettings } } : undefined)
  }
  return { username, password, errors, setUsername, setPassword, handleSubmit,
    submitting: auth.pending || auth.loading || auth.state.status === 'restoring',
    connectionState: connection.status.state, openConnectionSettings: connection.openConnectionSettings }
}
