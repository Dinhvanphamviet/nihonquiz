import type { ReactElement } from 'react'
import { useConnectionStatus } from '@/hooks/useConnectionStatus'

const labels = {
  disconnected: 'Chưa kết nối', connecting: 'Đang kết nối',
  connected: 'Đã kết nối', reconnecting: 'Đang kết nối lại',
}

export default function App(): ReactElement {
  const { status, loading, pending, error, connect, disconnect } = useConnectionStatus()

  return (
    <div>
      NihonQuiz
      <p role="status" aria-live="polite">
        Kết nối máy chủ: {loading ? 'Đang kiểm tra' : labels[status.state]}
      </p>
      {(error || status.message) && <p role="alert">{error ?? status.message}</p>}
      {status.state === 'connected' && <p>Bạn chưa đăng nhập.</p>}
      <button disabled={loading || pending || status.state !== 'disconnected'} onClick={() => { void connect() }}>Kết nối</button>
      <button disabled={loading || status.state === 'disconnected'} onClick={() => { void disconnect() }}>Ngắt kết nối</button>
    </div>
  )
}
