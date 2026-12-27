import { useEffect, useRef, useState } from 'react'
import type { ExamQuestion } from '@shared/models'
import { useExamGateway } from './gateway'
import { isPreviewExam } from './previewAdapter'

export function useExamMedia(examId: string, question: Pick<ExamQuestion, 'assets'> | undefined, enabled: boolean, review = false) {
  const api = useExamGateway()
  const [retry, setRetry] = useState(0)
  const cache = useRef(new Map<string, { url: string; bytes: number }>())
  const [state, setState] = useState<{
    examId: string; question: Pick<ExamQuestion, 'assets'>; assets: Record<string, string>; pending: boolean; failed: boolean
  }>()
  useEffect(() => {
    if (!enabled || isPreviewExam(examId) || !question?.assets.length) return
    let active = true
    const abort = new AbortController()
    const assets: Record<string, string> = {}
    const publish = (pending: boolean, failed: boolean) => {
      if (active) setState({ examId, question, assets: { ...assets }, pending, failed })
    }
    publish(true, false)
    void (async () => {
      let failed = false
      for (const asset of question.assets) {
        if (!active) return
        const key = `${asset.id}:${asset.sha256}:${asset.byte_size}`
        const cached = review ? cache.current.get(key) : undefined
        if (cached) {
          assets[asset.id] = cached.url
          publish(true, failed)
          continue
        }
        try {
          const { url } = await api.getExamAsset(examId, asset.id, asset, review, abort.signal)
          if (!active) { URL.revokeObjectURL(url); return }
          assets[asset.id] = url
          if (review && asset.byte_size <= 32 * 1024 * 1024) {
            cache.current.set(key, { url, bytes: asset.byte_size })
            const currentUrls = new Set(Object.values(assets))
            let bytes = [...cache.current.values()].reduce((sum, value) => sum + value.bytes, 0)
            for (const [oldKey, old] of cache.current) {
              if (bytes <= 32 * 1024 * 1024) break
              if (currentUrls.has(old.url)) continue
              URL.revokeObjectURL(old.url); cache.current.delete(oldKey); bytes -= old.bytes
            }
          }
          publish(true, failed)
        } catch { failed = true }
      }
      publish(false, failed)
    })()
    return () => {
      active = false
      abort.abort()
      const retained = new Set([...cache.current.values()].map(asset => asset.url))
      Object.values(assets).forEach(url => { if (!retained.has(url)) URL.revokeObjectURL(url) })
    }
  }, [api, enabled, examId, question, retry, review])

  useEffect(() => () => {
    cache.current.forEach(asset => URL.revokeObjectURL(asset.url))
    cache.current.clear()
  }, [api, examId, review])

  const current = enabled && state?.examId === examId && state.question === question ? state : undefined
  return { assets: current?.assets ?? {}, pending: current?.pending ?? (enabled && !isPreviewExam(examId) && !!question?.assets.length), failed: current?.failed,
    reload: () => setRetry(value => value + 1) }
}
