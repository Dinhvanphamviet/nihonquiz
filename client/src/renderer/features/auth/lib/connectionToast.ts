import { toast } from 'sonner'

export function notifyConnectionRequired(action: 'đăng nhập' | 'đăng ký', openConnection: () => void) {
  toast.warning(`Vui lòng kết nối máy chủ để ${action}.`, {
    id: 'auth-connection-required',
    duration: 5000,
    action: { label: 'Kết nối', onClick: openConnection },
  })
}
