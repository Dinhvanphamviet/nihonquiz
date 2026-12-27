import { useEffect, useRef, useState, type FormEvent } from 'react'
import { toast } from 'sonner'
import { useAuth } from './useAuth'
import { useConnection } from '@/app/providers'
import { validateSignUp, type FieldErrors } from '../lib/validation'
import { notifyConnectionRequired } from '../lib/connectionToast'

export function useSignUp({ onSuccess }: { onSuccess: () => void }) {
  const auth = useAuth(), connection = useConnection()
  const [values, setValues] = useState({ displayName: '', username: '', password: '', confirmPassword: '' })
  const [errors, setErrors] = useState<FieldErrors>({})
  const live = useRef(false), busy = useRef(false)
  useEffect(() => { live.current = true; return () => { live.current = false } }, [])
  const setField = (field: keyof typeof values, value: string) => setValues(current => ({ ...current, [field]: value }))
  const handleSubmit = async (event: FormEvent) => {
    event.preventDefault()
    if (busy.current || auth.pending || auth.loading || auth.state.status !== 'unauthenticated') return
    const next = validateSignUp(values)
    setErrors(next)
    if (Object.keys(next).length) return
    if (connection.status.state !== 'connected') {
      notifyConnectionRequired('đăng ký', connection.openConnectionSettings)
      return
    }
    busy.current = true
    const result = await auth.register({ username: values.username, display_name: values.displayName.trim(), password: values.password })
    busy.current = false
    if (!live.current) return
    setValues(current => ({ ...current, password: '', confirmPassword: '' }))
    if (result?.ok) onSuccess()
    else if (result) toast.error(result.error.message, connection.status.state !== 'connected'
      ? { action: { label: 'Kiểm tra kết nối', onClick: connection.openConnectionSettings } } : undefined)
  }
  return { values, errors, setField, handleSubmit,
    submitting: auth.pending || auth.loading || auth.state.status === 'restoring',
    connectionState: connection.status.state, openConnectionSettings: connection.openConnectionSettings }
}
