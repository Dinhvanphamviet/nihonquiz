import { useState } from 'react'
import { Link, useNavigate } from 'react-router'
import { ArrowLeft, Plus, RefreshCw, Trash2 } from 'lucide-react'
import type { AvailableQuestionType, QuestionTypeCode } from '@shared/models'
import { PageHeader } from '@/components/layout/pageHeader'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { useRooms, useRoomsState, useRoomPageMounted } from '../hooks/useRooms'
import { buildRoomConfig, initialConfig, jlptDurationMinutes, typeNames, type ConfigDraft } from '../model/config'
import { ConfigSelect } from '../components/configSelect'
import { RoomError, RoomFeedback } from '../components/roomFeedback'
import { ExamConfigurationSummary } from '../components/examConfigurationSummary'
import { useExamCatalog } from '../hooks/useExamCatalog'
export function CreateRoomPage() {
  const store = useRooms(), { busy } = useRoomsState(), navigate = useNavigate()
  const mounted = useRoomPageMounted()
  const [draft, setDraft] = useState<ConfigDraft>(initialConfig)
  const [error, setError] = useState<string | null>(null)
  const byType = draft.kind === 'custom_by_type', jlpt = draft.kind === 'jlpt_total'
  const { topics, types, loading, error: catalogError, retry } = useExamCatalog(store.api, byType, draft.level, draft.topic)
  const update = (patch: Partial<ConfigDraft>) => { setDraft(previous => ({ ...previous, ...patch })); setError(null) }
  return <>
    <PageHeader title="Tạo phòng thi" compact actions={<Button variant="outline" asChild><Link to="/app/rooms"><ArrowLeft className="size-4" />Danh sách phòng</Link></Button>} />
    <RoomFeedback />
    <form className="@container/config mt-6 min-w-0" onSubmit={async event => {
      event.preventDefault()
      try {
        const config = buildRoomConfig(draft)
        if (byType && draft.types.some(row => !types.some(type => type.question_type === row.question_type))) throw new Error('Dạng câu hỏi đã thay đổi. Vui lòng chọn lại theo danh mục hiện tại.')
        const result = await store.write('createRoom', { config })
        if (result && mounted.current) navigate(`/app/rooms/${result.room.exam_id}`, { replace: true })
      } catch (error) { if (mounted.current) setError(error instanceof Error ? error.message : 'Không thể tạo phòng. Vui lòng thử lại.') }
    }}>
      <div className="grid min-w-0 items-start gap-5 @min-[880px]/config:grid-cols-[minmax(0,1fr)_280px] @min-[1200px]/config:grid-cols-[minmax(0,1fr)_300px] @min-[1500px]/config:grid-cols-[minmax(0,1fr)_330px]">
      <fieldset disabled={busy} className="min-w-0 rounded-2xl border border-[#dfdbd4] bg-white p-6">
        <legend className="sr-only">Cấu hình phòng thi</legend>
        <div className="flex items-center justify-between gap-3"><h3 className="text-lg font-bold">Cấu hình bài thi</h3>
          <span role="status" data-slot="room-catalog-status" data-loading={loading} className="inline-flex size-5 shrink-0 items-center justify-center text-muted-foreground">
            <RefreshCw aria-hidden="true" className={`size-4 ${loading ? 'animate-spin motion-reduce:animate-none' : 'invisible'}`} />
            <span className="sr-only">{loading ? 'Đang tải danh mục…' : ''}</span>
          </span>
        </div>
        <div className="mt-5"><ConfigSelect id="room-kind" label="Cách tạo đề" value={draft.kind} onChange={kind => update({ kind: kind as ConfigDraft['kind'], level: draft.level === 'all' && kind !== 'custom_total' ? 'N5' : draft.level })} options={[
          { value: 'custom_total', label: 'Tùy chỉnh · Theo độ khó' }, { value: 'jlpt_total', label: 'Theo phần thi JLPT' }, { value: 'custom_by_type', label: 'Tùy chỉnh · Theo dạng câu hỏi' },
        ]} /></div>
        <div className="mt-5 grid gap-5 sm:grid-cols-2">
          <ConfigSelect id="room-level" label="Trình độ" value={draft.level} onChange={level => update({ level: level as ConfigDraft['level'], types: [] })} options={[
            ...(!byType && !jlpt ? [{ value: 'all', label: 'Tất cả trình độ' }] : []), ...['N5', 'N4', 'N3', 'N2', 'N1'].map(value => ({ value, label: value })),
          ]} />
          <ConfigSelect id="room-topic" label="Chủ đề" value={draft.topic} onChange={topic => update({ topic, types: [] })} disabled={loading} options={[{ value: 'all', label: 'Tất cả chủ đề' }, ...topics.map(topic => ({ value: String(topic.id), label: topic.name }))]} />
          <div><Label htmlFor="room-duration">{jlpt ? 'Thời lượng' : 'Thời lượng (phút)'}</Label>
            {jlpt ? <Input className="mt-2 bg-[#f8f6f2]" id="room-duration" readOnly value={draft.level === 'all' ? '' : `${jlptDurationMinutes[draft.level]} phút`} />
              : <Input className="mt-2" id="room-duration" type="number" min="1" step="1" value={draft.minutes} onChange={event => update({ minutes: event.target.value })} />}
          </div>
        </div>
        <div className="mt-6 border-t pt-5"><h3 className="font-bold">Phân bổ câu hỏi</h3>
          {!byType ? <div className="mt-4 grid grid-cols-2 gap-4 sm:grid-cols-5">{draft.quotas.map((quantity, index) => <div key={index}><Label htmlFor={`difficulty-${index}`}>Độ khó {index + 1}</Label><Input id={`difficulty-${index}`} className="mt-2" type="number" min="0" step="1" value={quantity} onChange={event => update({ quotas: draft.quotas.map((value, key) => key === index ? event.target.value : value) })} /></div>)}</div> : <>
            <p className="mt-2 text-sm text-muted-foreground">Số lượng tính theo câu hoặc nhóm của từng dạng. Các câu trong cùng nhóm luôn đi cùng nhau.</p>
            {draft.types.map((row, index) => {
              const inventory = types.find(type => type.question_type === row.question_type)
              const unit = inventory?.selection_unit === 'group' ? 'nhóm' : 'câu'
              const available = row.difficulty === 'any' ? inventory?.available_count : inventory?.[`level_${row.difficulty}_count` as keyof AvailableQuestionType]
              const patch = (value: Partial<typeof row>) => update({ types: draft.types.map((item, key) => key === index ? { ...item, ...value } : item) })
              return <div key={index} className="mt-4 rounded-xl border bg-[#fcfbf8] p-4">
                <div className="grid gap-4 sm:grid-cols-2"><ConfigSelect id={`type-${index}`} label="Dạng câu hỏi" value={row.question_type} onChange={value => patch({ question_type: value as QuestionTypeCode })} options={types.map(type => ({ value: type.question_type, label: typeNames[type.question_type] }))} />
                  <ConfigSelect id={`type-difficulty-${index}`} label="Độ khó" value={row.difficulty} onChange={difficulty => patch({ difficulty })} options={[{ value: 'any', label: 'Bất kỳ' }, ...['1', '2', '3', '4', '5'].map(value => ({ value, label: `Độ khó ${value}` }))]} />
                  <div><Label htmlFor={`quantity-${index}`}>Số {unit}</Label><Input className="mt-2" id={`quantity-${index}`} type="number" min="1" step="1" value={row.quantity} onChange={event => patch({ quantity: event.target.value })} /></div>
                  <div className="flex items-end justify-between gap-2"><p className="pb-2 text-xs text-muted-foreground">Hiện có {String(available ?? 0)} {unit}</p><Button type="button" variant="ghost" aria-label={`Xóa dòng ${index + 1}`} onClick={() => update({ types: draft.types.filter((_, key) => key !== index) })}><Trash2 className="size-4" /></Button></div>
                </div></div>
            })}
            <Button className="mt-4" type="button" variant="outline" disabled={loading || !types.length} onClick={() => update({ types: [...draft.types, { question_type: types[0].question_type, difficulty: 'any', quantity: '1' }] })}><Plus className="size-4" />Thêm dạng câu hỏi</Button>
          </>}
        </div>
        <RoomError message={catalogError} retry={retry} />
        {byType && <p role="status" className="mt-4 min-h-10 text-sm">{!loading && !catalogError && !types.length ? 'Chưa có dạng câu hỏi cho bộ lọc này. Hãy đổi trình độ hoặc chủ đề.' : null}</p>}
      </fieldset>
      <ExamConfigurationSummary draft={draft} topics={topics} types={types} busy={busy} loading={loading} catalogError={catalogError} error={error} />
      </div>
    </form>
  </>
}
