import { useEffect, useState, useSyncExternalStore } from 'react'
import { HistoryStore } from './store'

export function useExamHistory() {
  const [store] = useState(() => new HistoryStore(window.desktop))
  useEffect(() => store.start(), [store])
  return { ...useSyncExternalStore(store.subscribe, store.snapshot), reload: store.reload }
}
