import { useEffect, useRef, useState, type FormEvent } from 'react'
import { useAuth } from './useAuth'
import { useConnection } from '@/app/providers'
import { validateSignIn, type FieldErrors } from '../lib/validation'
import { notifyConnectionRequired } from '../lib/connectionToast'

export function useSignIn({ onSuccess }: { onSuccess: () => void }) {
  const auth = useAuth(), connection = useConnection()
  const [username, setUsername] = useState(''), [password, setPassword] = useState('')
  const [errors, setErrors] = useState<FieldErrors>({})
  const [formError, setFormError] = useState<string | null>(null)
  const live = useRef(false), busy = useRef(false)
  useEffect(() => { live.current = true; return () => { live.current = false } }, [])
  const handleSubmit = async (event: FormEvent) => {
    event.preventDefault()
    if (busy.current || auth.pending || auth.loading || auth.state.status !== 'unauthenticated') return
    const next = validateSignIn({ username, password })
    setErrors(next); setFormError(null)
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
    else if (result) setFormError(result.error.message)
  }
  return { username, password, errors, formError, setUsername, setPassword, handleSubmit,
    submitting: auth.pending || auth.loading || auth.state.status === 'restoring',
    connectionState: connection.status.state, openConnectionSettings: connection.openConnectionSettings }
}
