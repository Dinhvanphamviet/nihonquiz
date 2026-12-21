import { useEffect, useState, useSyncExternalStore } from 'react'
import type { DesktopAPI } from '@shared/desktop'
import type { JlptLevel } from '@shared/models'
import { ExamCatalog, typeFilterKey } from '../model/examCatalog'

export function useExamCatalog(api: DesktopAPI, byType: boolean, level: JlptLevel | 'all', topic: string) {
  const [catalog] = useState(() => new ExamCatalog(api))
  const topics = useSyncExternalStore(catalog.topics.subscribe, catalog.topics.snapshot)
  const types = useSyncExternalStore(catalog.types.subscribe, catalog.types.snapshot)
  const filter = byType && level !== 'all' ? { jlpt_level: level, topic_id: topic === 'all' ? null : Number(topic) } : null
  const key = filter ? typeFilterKey(filter) : null
  useEffect(() => catalog.start(), [catalog])
  useEffect(() => {
    catalog.setTypeFilter(byType && level !== 'all' ? { jlpt_level: level, topic_id: topic === 'all' ? null : Number(topic) } : null)
    return () => catalog.setTypeFilter(null)
  }, [catalog, byType, level, topic])
  const scoped = key === catalog.currentTypeKey()
  const typeError = key && scoped ? types.error : null
  const typeReady = key && types.data?.key === key
  const typeLoading = !!key && (!scoped || types.loading || (!typeReady && !typeError))
  return {
    topics: topics.data ?? [], types: typeReady ? types.data!.items : [],
    loading: topics.loading || (!topics.data && !topics.error) || typeLoading,
    error: topics.error ?? typeError, retry: () => catalog.retry(),
  }
}
