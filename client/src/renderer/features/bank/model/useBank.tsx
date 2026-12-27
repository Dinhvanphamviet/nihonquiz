import { BankConfirmProvider } from '../components/bankConfirm'
import { toast } from 'sonner'
import { createContext, useContext, useEffect, useRef, useState, type DependencyList, type ReactNode } from 'react'
import { Navigate, NavLink, Outlet } from 'react-router'
import type { IpcResult } from '@shared/ipc'
import { useAuth } from '@/features/auth/hooks/useAuth'
import { useConnection } from '@/app/providers'
import { Button } from '@/components/ui/button'

export async function bankData<T>(promise: Promise<IpcResult<T>>): Promise<T> {
  let result: IpcResult<T>
  try { result = await promise } catch { throw new Error('Không thể liên lạc với ứng dụng. Vui lòng thử lại.') }
  if (result.ok) return result.data
  if (result.error.code === 'FORBIDDEN') void window.desktop.getProfile().catch(() => {})
  throw Object.assign(new Error(result.error.message), { code: result.error.code })
}
function useOperations() {
  const alive=useRef(false), busy=useRef(false)
  useEffect(()=>{alive.current=true;return()=>{alive.current=false}},[])
  const [pending, setPending] = useState(false), [error, setError] = useState(''), [uncertain, setUncertain] = useState(false)
  return { pending, error, uncertain, acknowledge: () => { setUncertain(false); setError('') },
    async write<T>(call: () => Promise<IpcResult<T>>): Promise<T | undefined> {
      if (!alive.current || busy.current || uncertain) return
      busy.current=true
      setPending(true); setError('')
      try { const result=await bankData(call());return alive.current?result:undefined } catch (error) {
        if(!alive.current)return
        const message = error instanceof Error ? error.message : 'Chưa thể lưu dữ liệu.'
        setError(message)
        if (error && typeof error === 'object' && 'code' in error && error.code === 'OUTCOME_UNKNOWN') setUncertain(true)
        else toast.error(message)
      } finally { busy.current=false;if(alive.current)setPending(false) }
    },
  }
}
const Context = createContext<ReturnType<typeof useOperations> | null>(null)
function Workspace({ children }: { children: ReactNode }) {
  const operations = useOperations()
  return <Context.Provider value={operations}><BankConfirmProvider>
    <div className="mb-6 flex flex-wrap gap-2 border-b border-[#e2ded7] pb-4">{[['/app/bank','Câu hỏi'],['/app/bank/assets','Media']].map(([to,label]) =>
      <NavLink key={to} end to={to} className={({isActive})=>`rounded-lg px-4 py-2 text-sm font-semibold ${isActive?'bg-[#f0e4e2] text-[#91363a]':'text-muted-foreground hover:bg-white'}`}>{label}</NavLink>)}</div>
    {operations.uncertain && operations.error && <div role="alert" className="mb-5 rounded-xl border border-[#e1c6c3] bg-white p-4 text-sm">
      <p>{operations.error}</p>{operations.uncertain && <div className="mt-3 flex gap-3"><NavLink className="underline" to="/app/bank">Kiểm tra danh sách</NavLink><Button size="sm" variant="outline" onClick={operations.acknowledge}>Đã kiểm tra</Button></div>}
    </div>}{children}
  </BankConfirmProvider></Context.Provider>
}
export function BankLayout() {
  const { state } = useAuth(), { status, openConnectionSettings } = useConnection()
  const [epoch, setEpoch] = useState(0)
  useEffect(() => window.desktop.onConnectionStatus(() => setEpoch(value=>value+1)), [])
  if (state.user?.role !== 'admin') return <Navigate to="/app" replace />
  if (status.state !== 'connected') return <section className="rounded-2xl border bg-white p-6"><h2 className="text-xl font-bold">Chưa kết nối máy chủ</h2><p className="my-4 text-muted-foreground">Kết nối lại để quản lý kho câu hỏi.</p><Button onClick={openConnectionSettings}>Cài đặt kết nối</Button></section>
  return <Workspace key={`${state.user.id}:${epoch}`}><Outlet /></Workspace>
}
export function useBank() {
  const value=useContext(Context), alive=useRef(false)
  useEffect(()=>{alive.current=true;return()=>{alive.current=false}},[])
  if(!value)throw new Error('BankLayout required')
  return {...value,async write<T>(call:()=>Promise<IpcResult<T>>):Promise<T|undefined>{
    if(!alive.current)return
    const result=await value.write(call)
    return alive.current?result:undefined
  }}
}
/** Chỉ giữ dữ liệu khi người dùng tải lại cùng truy vấn. Đổi bộ lọc hoặc trang thì lấy dữ liệu mới. */
export function useBankRead<T>(load: (signal: AbortSignal) => Promise<T>, deps: DependencyList) {
  const [revision, refresh] = useState(0)
  const [state, setState] = useState<{ deps: DependencyList; data: T | null; loading: boolean; error: string }>({ deps: [...deps], data: null, loading: true, error: '' })
  const sameQuery = (previous: DependencyList) => previous.length === deps.length && deps.every((value, index) => Object.is(value, previous[index]))
  useEffect(() => {
    let active = true
    const controller = new AbortController()
    setState(previous => ({ deps: [...deps], data: sameQuery(previous.deps) ? previous.data : null, loading: true, error: '' }))
    void load(controller.signal).then(data => { if (active) setState({ deps: [...deps], data, loading: false, error: '' }) }, () => {
      if (active) setState({ deps: [...deps], data: null, loading: false, error: 'Chưa tải được dữ liệu. Hãy kiểm tra kết nối và thử lại.' })
    })
    return () => { active = false; controller.abort() }
  }, [...deps, revision])
  // Ẩn kết quả truy vấn cũ ngay ở lượt hiển thị trước khi effect phía trên chạy.
  return { ...(sameQuery(state.deps) ? state : { data: null, loading: true, error: '' }), reload: () => refresh(value=>value+1) }
}
