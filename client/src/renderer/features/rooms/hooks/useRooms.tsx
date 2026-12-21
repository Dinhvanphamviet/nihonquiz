import { createContext, useContext, useEffect, useRef, useState, useSyncExternalStore, type ReactNode } from 'react'
import { RoomsStore } from '../model/store'

const Context = createContext<RoomsStore | null>(null)
export function RoomsProvider({ children }: { children: ReactNode }) {
  const [store] = useState(() => new RoomsStore(window.desktop))
  useEffect(() => store.start(), [store])
  return <Context.Provider value={store}>{children}</Context.Provider>
}
export function useRooms() {
  const store = useContext(Context)
  if (!store) throw new Error('RoomsProvider is required')
  return store
}
export function useRoomsState() { const store = useRooms(); return useSyncExternalStore(store.subscribe, store.snapshot) }
export function useRoomList() { const store = useRooms(); return useSyncExternalStore(store.list.subscribe, store.list.snapshot) }
export function useRoomAccess() { const store = useRooms(); return useSyncExternalStore(store.access.subscribe, store.access.snapshot) }
export function useRoom() { const store = useRooms(); return useSyncExternalStore(store.detail.subscribe, store.detail.snapshot) }
export function useRoomPageMounted() {
  const mounted = useRef(false)
  useEffect(() => { mounted.current = true; return () => { mounted.current = false } }, [])
  return mounted
}
