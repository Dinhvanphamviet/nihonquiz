import { ArrowRight, LoaderCircle } from 'lucide-react'
import type { AvailableQuestionType, Topic } from '@shared/models'
import { Button } from '@/components/ui/button'
import { jlptDurationMinutes, jlptSectionMinutes, typeNames, type ConfigDraft } from '../model/config'

function count(text: string): number | null {
  const value = Number(text)
  return /^\d+$/.test(text) && Number.isSafeInteger(value) && value >= 0 ? value : null
}
function sum(values: (number | null)[]): number | null {
  if (values.some(value => value === null)) return null
  const total = values.reduce<number>((total, value) => total + value!, 0)
  return Number.isSafeInteger(total) ? total : null
}

export function ExamConfigurationSummary({ draft, topics, types, busy, loading, catalogError, error }: {
  draft: ConfigDraft; topics: Topic[]; types: AvailableQuestionType[];
  busy: boolean; loading: boolean; catalogError: string | null; error: string | null
}) {
  const jlpt = draft.kind === 'jlpt_total', byType = draft.kind === 'custom_by_type'
  const minutes = jlpt ? draft.level === 'all' ? null : jlptDurationMinutes[draft.level] : count(draft.minutes)
  const total = sum(draft.quotas.map(count))
  const topic = topics.find(topic => String(topic.id) === draft.topic)?.name
  const quantities = draft.types.map(row => ({ row, type: types.find(type => type.question_type === row.question_type) }))
  const unitsKnown = quantities.every(item => item.type)
  const questions = unitsKnown ? sum(quantities.filter(item => item.type?.selection_unit === 'question').map(item => count(item.row.quantity))) : null
  const groups = unitsKnown ? sum(quantities.filter(item => item.type?.selection_unit === 'group').map(item => count(item.row.quantity))) : null
  return <aside aria-label="Tóm tắt phòng thi" className="min-w-0 self-start overflow-hidden @min-[880px]/config:sticky @min-[880px]/config:top-0 rounded-2xl border border-[#dfdbd4] bg-[#fcfbf8]">
    <div className="p-5">
      <h3 className="text-sm font-semibold text-[#746f69]">Xem lại trước khi tạo</h3>
      <p className="mt-4 text-xl font-bold tracking-tight text-[#292725]">{draft.level === 'all' ? 'Tất cả trình độ' : draft.level} <span className="mx-1 font-normal text-[#b3aaa0]">·</span> {minutes ?? '—'} phút</p>
      <p className="mt-1.5 text-sm text-[#817b75]">{jlpt ? 'Theo phần thi JLPT' : 'Đề tùy chỉnh'}</p>
      {!byType ? <p data-slot="room-summary-total" className="mt-5 text-3xl font-bold tabular-nums text-[#91363a]">{total ?? '—'}<span className="ml-2 text-sm font-medium text-[#746f69]">câu hỏi</span></p>
        : <div data-slot="room-summary-units" className="mt-5 flex flex-wrap gap-x-5 gap-y-2 text-lg font-bold tabular-nums text-[#91363a]">
          <span>{questions ?? '—'} <span className="text-sm font-medium text-[#746f69]">câu độc lập</span></span>
          <span>{groups ?? '—'} <span className="text-sm font-medium text-[#746f69]">nhóm bài</span></span>
        </div>}
      {!jlpt && topic && <p className="mt-3 break-words text-xs leading-5 text-[#817b75]">Chủ đề: {topic}</p>}
    </div>
    <div className="border-t border-[#e8e3dc] px-5 py-4">
      <h4 className="text-xs font-semibold uppercase tracking-wide text-[#817b75]">{jlpt ? 'Cấu trúc đề' : byType ? 'Dạng bài đã chọn' : 'Phân bố độ khó'}</h4>
      {jlpt ? <dl className="mt-3 space-y-2.5 text-sm">{draft.level !== 'all' && jlptSectionMinutes[draft.level].map((minutes, index) => <div key={index} className="flex justify-between gap-3"><dt className="text-[#746f69]">Phần {index + 1}</dt><dd data-slot="jlpt-section-duration" className="font-semibold tabular-nums">{minutes} phút</dd></div>)}</dl>
        : !byType ? <dl className="mt-3 space-y-2.5 text-sm">
          {draft.quotas.map((value, index) => count(value) !== null && Number(value) > 0 ? <div key={index} className="flex justify-between gap-3"><dt className="text-[#746f69]">Mức {index + 1}</dt><dd className="font-semibold tabular-nums">{value} câu</dd></div> : null)}
          {!draft.quotas.some(value => (count(value) ?? 0) > 0) && <div className="text-xs text-[#817b75]">Chưa có câu hỏi.</div>}
        </dl> : <ul className="mt-3 space-y-3 text-sm">
          {quantities.map(({ row, type }, index) => <li key={index} className="flex items-start justify-between gap-3">
            <div className="min-w-0"><p className="break-words text-[#45413e]">{typeNames[row.question_type]}</p><p className="mt-0.5 text-xs text-[#817b75]">{row.difficulty === 'any' ? 'Bất kỳ độ khó' : `Mức ${row.difficulty}`}</p></div>
            <span className="shrink-0 text-right font-semibold tabular-nums">{count(row.quantity) ?? '—'} {type?.selection_unit === 'group' ? 'nhóm' : type ? 'câu' : 'đơn vị'}</span>
          </li>)}
          {!quantities.length && <li className="text-xs text-[#817b75]">Chưa chọn dạng bài.</li>}
        </ul>}
    </div>
    <div className="border-t border-[#e8e3dc] p-6">
      {error && <p role="alert" className="mb-4 rounded-lg border border-[#e0cbc8] bg-[#fffafa] p-3 text-sm leading-6 text-[#a53a3d]">{error}</p>}
      <Button type="submit" className="h-10 w-full" disabled={busy || loading || !!catalogError}>
        {busy ? <LoaderCircle className="size-4 animate-spin" /> : <ArrowRight className="size-4" />}
        {busy ? 'Đang tạo phòng…' : 'Tạo phòng thi'}
      </Button>
    </div>
  </aside>
}
