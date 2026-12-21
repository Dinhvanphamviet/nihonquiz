import { FlaskConical } from 'lucide-react'
import { useExamGateway } from '../model/gateway'
import { isPreviewExam } from '../model/previewAdapter'
export function PreviewNotice({ examId }: { examId?: string }) {
  const api = useExamGateway()
  if (!api.previewOnly && !isPreviewExam(examId ?? '')) return null
  return <div data-slot="exam-preview-notice" className="mt-3 flex shrink-0 flex-wrap items-center gap-x-4 gap-y-1 text-xs leading-5 text-muted-foreground">
    <span className="inline-flex items-center gap-1.5"><FlaskConical aria-hidden className="size-3.5" />Bản mẫu giao diện · Không lưu bài lên máy chủ</span>
  </div>
}
