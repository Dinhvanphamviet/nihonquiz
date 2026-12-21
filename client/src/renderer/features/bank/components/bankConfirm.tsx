import { createContext, useCallback, useContext, useEffect, useRef, useState, type ReactNode } from 'react'
import { AlertDialog, AlertDialogAction, AlertDialogCancel, AlertDialogContent, AlertDialogDescription, AlertDialogFooter, AlertDialogHeader, AlertDialogTitle } from '@/components/ui/alert-dialog'

type Options = { title?: string; action?: string; cancel?: string }
type Confirm = (description: string, options?: Options) => Promise<boolean>
const Context = createContext<Confirm | null>(null)

export function BankConfirmProvider({ children }: { children: ReactNode }) {
  const [dialog, setDialog] = useState<({ description: string } & Options) | null>(null)
  const pending = useRef<((value: boolean) => void) | null>(null)
  const opener = useRef<HTMLElement | null>(null)
  const confirm = useCallback<Confirm>((description, options = {}) => {
    if (pending.current) return Promise.resolve(false)
    opener.current = document.activeElement instanceof HTMLElement ? document.activeElement : null
    return new Promise(resolve => { pending.current = resolve; setDialog({ description, ...options }) })
  }, [])
  function finish(value: boolean) { const resolve = pending.current; pending.current = null; setDialog(null); resolve?.(value) }
  useEffect(() => () => { pending.current?.(false); pending.current = null }, [])
  return <Context.Provider value={confirm}>{children}
    <AlertDialog open={!!dialog} onOpenChange={open => { if (!open) finish(false) }}>
      <AlertDialogContent onCloseAutoFocus={event => { event.preventDefault(); if (opener.current?.isConnected) opener.current.focus() }}>
        <AlertDialogHeader><AlertDialogTitle>{dialog?.title ?? 'Xác nhận thay đổi'}</AlertDialogTitle><AlertDialogDescription>{dialog?.description}</AlertDialogDescription></AlertDialogHeader>
        <AlertDialogFooter><AlertDialogCancel onClick={() => finish(false)}>{dialog?.cancel ?? 'Hủy'}</AlertDialogCancel><AlertDialogAction onClick={() => finish(true)}>{dialog?.action ?? 'Đồng ý'}</AlertDialogAction></AlertDialogFooter>
      </AlertDialogContent>
    </AlertDialog>
  </Context.Provider>
}
export function useBankConfirm(): Confirm {
  const confirm = useContext(Context)
  if (!confirm) throw new Error('BankConfirmProvider required')
  return confirm
}
