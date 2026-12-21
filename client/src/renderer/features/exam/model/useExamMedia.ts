import { useEffect, useState } from 'react'
import type { ExamGroup } from '@shared/models'
import { useExamGateway } from './gateway'
import { isPreviewExam } from './previewAdapter'

export function useExamMedia(examId: string, group: ExamGroup | undefined, enabled: boolean, review = false) {
  const api = useExamGateway()
  const [retry, setRetry] = useState(0)
  const [state, setState] = useState<{
    examId: string; group: ExamGroup; assets: Record<string, string>; pending: boolean; failed: boolean
  }>()
  useEffect(() => {
    if (!enabled || isPreviewExam(examId) || !group?.assets.length) return
    let active = true
    const assets: Record<string, string> = {}
    const publish = (pending: boolean, failed: boolean) => {
      if (active) setState({ examId, group, assets: { ...assets }, pending, failed })
    }
    publish(true, false)
    void (async () => {
      let failed = false
      for (const asset of group.assets) {
        if (!active) return
        try {
          const { url } = await api.getExamAsset(examId, asset.id, asset, review)
          if (!active) { URL.revokeObjectURL(url); return }
          assets[asset.id] = url
          publish(true, failed)
        } catch { failed = true }
      }
      publish(false, failed)
    })()
    return () => {
      active = false
      Object.values(assets).forEach(url => URL.revokeObjectURL(url))
    }
  }, [api, enabled, examId, group, retry, review])

  const current = enabled && state?.examId === examId && state.group === group ? state : undefined
  return { assets: current?.assets ?? {}, pending: current?.pending, failed: current?.failed,
    reload: () => setRetry(value => value + 1) }
}
