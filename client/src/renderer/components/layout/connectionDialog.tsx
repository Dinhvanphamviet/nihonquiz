import { LoaderCircle } from 'lucide-react'
import { useEffect, useRef, useState, type FormEvent } from 'react'
import { toast } from 'sonner'
import { useConnection } from '@/app/providers'
import { Button } from '@/components/ui/button'
import { Dialog, DialogContent, DialogDescription, DialogTitle } from '@/components/ui/dialog'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { isValidConnectionHost, normalizeConnectionSettings } from '@shared/validation'

const labels = { disconnected: 'Chưa kết nối', connecting: 'Đang kết nối…', connected: 'Đã kết nối', reconnecting: 'Đang kết nối lại…' }

export function ConnectionDialog() {
  const connection = useConnection()
  const { status, loading, pending, error } = connection
  const opening = status.state === 'connecting' || status.state === 'reconnecting'
  const [host, setHost] = useState(''), [port, setPort] = useState('')
  const [reading, setReading] = useState(false)
  const [settingsError, setSettingsError] = useState<string | null>(null)
  const [hostError, setHostError] = useState<string | null>(null), [portError, setPortError] = useState<string | null>(null)
  const submitting = useRef(false)
  const closeOnConnect = useRef(false)
  const message = settingsError ?? error ?? status.message
  useEffect(() => {
    if (connection.settingsOpen && message) toast.error(message, { id: 'connection-error' })
    else toast.dismiss('connection-error')
  }, [connection.settingsOpen, message])
  useEffect(() => {
    if (!connection.settingsOpen) { closeOnConnect.current = false; return }
    if (closeOnConnect.current && !loading && !pending && !error && status.state === 'connected') {
      closeOnConnect.current = false
      connection.setSettingsOpen(false)
    }
  }, [connection.settingsOpen, connection.setSettingsOpen, status.state, loading, pending, error])
  useEffect(() => {
    if (!connection.settingsOpen) return
    let active = true
    setReading(true); setSettingsError(null); setHostError(null); setPortError(null)
    void window.desktop.getConnectionSettings().then(result => {
      if (!active) return
      if (result.ok) { setHost(result.data?.host ?? ''); setPort(result.data ? String(result.data.port) : '') }
      else setSettingsError(result.error.message)
      setReading(false)
    }, () => {
      if (active) { setSettingsError('Không thể đọc cài đặt kết nối. Vui lòng nhập địa chỉ và cổng.'); setReading(false) }
    })
    return () => { active = false }
  }, [connection.settingsOpen])
  const save = async (event: FormEvent) => {
    event.preventDefault()
    if (submitting.current || reading || pending) return
    const nextHostError = !host.trim() ? 'Vui lòng nhập địa chỉ máy chủ.'
      : !isValidConnectionHost(host.trim()) ? 'Địa chỉ máy chủ chưa đúng. Ví dụ: 192.168.1.10.' : null
    const nextPortError = !/^\d+$/.test(port) || Number(port) < 1 || Number(port) > 65535 ? 'Cổng phải là số nguyên từ 1 đến 65535.' : null
    setHostError(nextHostError); setPortError(nextPortError)
    const result = normalizeConnectionSettings({ host, port: Number(port) })
    if (nextHostError || nextPortError || !result.ok) return
    submitting.current = true
    closeOnConnect.current = true
    setSettingsError(null)
    try { await connection.saveAndConnect(result.value) } finally { submitting.current = false }
  }
  return <Dialog open={connection.settingsOpen} onOpenChange={connection.setSettingsOpen}>
    <DialogContent className="w-[calc(100%-2rem)] max-w-[480px] p-7">
      <DialogTitle className="text-[22px] font-semibold tracking-[-0.025em]">Cài đặt máy chủ</DialogTitle>
      <DialogDescription className="mt-2 text-sm text-[#77716c]">Nhập IP hoặc tên máy chủ trong mạng LAN. Ứng dụng sẽ ghi nhớ cho lần sau.</DialogDescription>
      <form onSubmit={save} className="mt-6">
        <div className="grid grid-cols-[minmax(0,1fr)_100px] gap-3">
          <div>
            <Label htmlFor="connection-host" className="text-sm font-semibold">Địa chỉ máy chủ</Label>
            <Input id="connection-host" value={host} disabled={reading || pending} onChange={event => { setHost(event.target.value); setHostError(null) }}
              autoComplete="off" spellCheck={false} placeholder="Ví dụ: 192.168.1.10" className="mt-2 h-11 font-mono"
              aria-invalid={!!hostError} aria-describedby={hostError ? 'connection-host-error' : undefined} />
            {hostError && <p id="connection-host-error" className="mt-1.5 text-xs text-[#963f3f]">{hostError}</p>}
          </div>
          <div>
            <Label htmlFor="connection-port" className="text-sm font-semibold">Cổng</Label>
            <Input id="connection-port" value={port} disabled={reading || pending} onChange={event => { setPort(event.target.value); setPortError(null) }}
              inputMode="numeric" autoComplete="off" placeholder="8443" className="mt-2 h-11 font-mono"
              aria-invalid={!!portError} aria-describedby={portError ? 'connection-port-error' : undefined} />
            {portError && <p id="connection-port-error" className="mt-1.5 text-xs text-[#963f3f]">{portError}</p>}
          </div>
        </div>
      <div className="mt-6">
        <p role="status" aria-live="polite" className="rounded-full bg-[#f0efed] px-3 py-2 text-sm font-semibold text-[#68635e]">
          {loading ? 'Đang kiểm tra kết nối…' : labels[status.state]}
        </p>
      </div>
      <div className="mt-6 flex justify-end gap-2.5">
        <Button variant="outline" disabled={loading || status.state === 'disconnected'} onClick={() => { void connection.disconnect() }}>
          {opening ? 'Hủy kết nối' : 'Ngắt kết nối'}
        </Button>
        <Button type="submit" disabled={reading || pending}>
          {pending && <LoaderCircle className="size-4 animate-spin" />}{pending ? 'Đang kết nối…' : 'Lưu và kết nối'}
        </Button>
      </div>
      </form>
    </DialogContent>
  </Dialog>
}
