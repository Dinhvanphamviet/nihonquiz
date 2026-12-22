import { authoringMode, prepareIndividualSave } from '../model/authoringMode'
import { authoringPolicy } from '../model/authoringPolicy'
import { contentOptionIssues, ordinaryTextIssues, prepareTextQuestion } from '../model/simpleText'
import { newCompositionIds, prepareCompositionQuestion } from '../model/composition'
import { applyCommonClassification, commonClassification, groupQuestionIssues, groupMaterialIssues } from '../model/groupAuthoring'
import { FieldFeedback } from '../components/authoring/feedback'
import { QuestionMetadataFields } from '../components/authoring/questionMetadataFields'
import { hasUnsavedTypeContent, resetUnsavedQuestionType } from '../model/newQuestionType'
import { useBankConfirm } from '../components/bankConfirm'
import { useEffect, useRef, useState } from 'react'
import { useNavigate, useParams } from 'react-router'
import { toast } from 'sonner'
import type { BankGroupInput, BankQuestionInput, Difficulty, JlptLevel } from '@shared/models'
import { Button } from '@/components/ui/button'
import { PageHeader } from '@/components/layout/pageHeader'
import { Dialog, DialogContent, DialogHeader, DialogTitle, DialogDescription } from '@/components/ui/dialog'
import { bankData, useBank, useBankRead } from '../model/useBank'
import { classifyBankEntry } from '../model/classification'
import { loadBankTopics } from '../model/catalog'
import { newGroup, newQuestion, prepareGroupEdit, reorder, textDocument, validEditorInput } from '../model/editor'
import { authoringIssues, type AuthoringIssue } from '../model/authoring'
import type { PickMedia } from '../components/contentEditor'
import { EditorSelect } from '../components/editorSelect'
import { QuestionAuthor } from '../components/questionAuthor'
import { GroupPreview } from '../components/groupPreview'
import { SharedMaterialsEditor } from '../components/authoring/sharedMaterialsEditor'
import { ShortReadingPassage } from '../components/authoring/shortReadingPassage'
import { QuestionInstructions } from '../components/authoring/questionInstructions'
import { ReadStatus, field, panel } from '../components/common'
import { AssetsPanel } from './assetsPage'

export function GroupEditorPage({ initialMode = 'group' }: { initialMode?: 'single' | 'group' }) {
  const confirm = useBankConfirm()
  const { groupId } = useParams(), navigate = useNavigate(), ops = useBank()
  const id = groupId ? Number(groupId) : null
  const data = useBankRead(async () => {
    if (id !== null && (!Number.isSafeInteger(id) || id < 1)) throw new Error('Mã nhóm không hợp lệ.')
    const [topics, catalog, detail] = await Promise.all([loadBankTopics(), bankData(window.desktop.getBankTypeCatalog({})), id ? bankData(window.desktop.getBankGroup({ group_id: id })) : Promise.resolve(null)])
    return { topics, types: catalog.items, detail: detail?.group ?? null }
  }, [id, initialMode])
  const [group, setGroup] = useState<BankGroupInput | null>(null), [dirty, setDirty] = useState(false)
  const [mode, setMode] = useState<'single' | 'group'>(initialMode), [index, setIndex] = useState(0)
  const [levels, setLevels] = useState<(JlptLevel | null)[]>([])
  const [templateRevision, setTemplateRevision] = useState(0)
  const [issues, setIssues] = useState<AuthoringIssue[]>([])
  const [picker, setPicker] = useState<{ kind: 'image' | 'audio'; accept: (id: string) => void } | null>(null), [preview, setPreview] = useState(false)
  const dialogOpener = useRef<HTMLButtonElement | null>(null)
  const selectionSnapshot = useRef({ group, id, index })
  selectionSnapshot.current = { group, id, index }
  useEffect(() => { setGroup(null); setPicker(null); setPreview(false); setIssues([]); setIndex(0) }, [id, initialMode])
  useEffect(() => {
    if (!data.data) return
    const next = data.data.detail ? prepareGroupEdit(data.data.detail) : newGroup()
    setGroup(next); setLevels(next.questions.map(question => question.jlpt_level)); setDirty(false); setIndex(0)
    setMode(authoringMode(next, data.data.types.find(t => t.code === next.questions[0]?.question_type), data.data.detail ? 'single' : initialMode))
  }, [data.data, initialMode])
  const kind = group && data.data ? classifyBankEntry(group, data.data.types) : 'unknown'
  const locked = ops.pending || ops.uncertain || data.loading
  const current = group?.questions[index]
  const selectedType = data.data?.types.find(type => type.code === current?.question_type)
  const resolvedMode = group ? authoringMode(group, selectedType, mode) : mode
  const compact = resolvedMode === 'single'
  const shortReading = compact && selectedType?.code === 'reading_short'
  const individualListening = compact && selectedType?.category === 'listening'
  const canAddQuestion = !selectedType || selectedType.code === 'text_grammar' || selectedType.code === 'listening_integrated' || selectedType.category === 'reading' && selectedType.code !== 'reading_short'
  const individualMaterial = compact && (selectedType?.category === 'reading' || selectedType?.category === 'listening')
  useEffect(() => { if (group && (selectedType || group.questions.length !== 1)) setMode(resolvedMode) }, [resolvedMode, selectedType?.code, group?.questions.length])
  const common = !!group && !compact && commonClassification(group) && levels.every(level => level === levels[0])
  const listening = group?.questions.some(q => data.data?.types.find(t => t.code === q.question_type)?.category === 'listening') ?? false
  const pick: PickMedia = (kind, accept, opener) => { dialogOpener.current = opener ?? null; setPicker({ kind, accept }) }
  const restoreFocus = (event: { preventDefault: () => void }) => { event.preventDefault(); if (dialogOpener.current?.isConnected) dialogOpener.current.focus() }
  function change(next: BankGroupInput) { setGroup(next); setDirty(true); setIssues([]) }
  function question(next: BankQuestionInput) { if (group) change({ ...group, ...(individualMaterial && next.difficulty !== current?.difficulty ? { difficulty: next.difficulty } : {}), questions: group.questions.map((q, i) => i === index ? next : q) }) }
  async function selectType(next: BankQuestionInput) {
    if (!group || locked) return
    if (id !== null || group.questions[index]?.question_type === next.question_type) { question(next); return }
    const snapshot = selectionSnapshot.current
    if (hasUnsavedTypeContent(group, index) && !await confirm(group.questions.length === 1
      ? 'Nội dung câu hỏi, các lựa chọn, hướng dẫn và ngữ liệu chưa lưu sẽ bị xóa để bắt đầu dạng mới.'
      : `Nội dung và các lựa chọn chưa lưu của câu ${index + 1} sẽ bị xóa. Các câu khác và ngữ liệu chung được giữ nguyên.`,
    { title: 'Đổi dạng câu hỏi?', action: 'Đổi dạng và xóa nội dung', cancel: 'Ở lại' })) return
    if (selectionSnapshot.current.group !== snapshot.group || selectionSnapshot.current.id !== snapshot.id || selectionSnapshot.current.index !== snapshot.index) return
    change(resetUnsavedQuestionType(group, index, next, data.data?.types.find(type => type.code === next.question_type)))
    setTemplateRevision(value => value + 1)
  }
  function groupMetadata(next: BankQuestionInput) { if (group) change(applyCommonClassification(group, next)) }
  async function groupType(next: BankQuestionInput) {
    if (!group || locked) return
    if (id !== null || group.questions[0]?.question_type === next.question_type) { groupMetadata(next); return }
    const snapshot = selectionSnapshot.current
    const hasContent = group.questions.some((_, i) => hasUnsavedTypeContent(group, i)) || group.stimuli.length > 0
    if (hasContent && !await confirm('Nội dung các câu hỏi, lựa chọn, hướng dẫn và ngữ liệu chưa lưu của nhóm sẽ bị xóa để bắt đầu dạng mới.', { title: 'Đổi dạng của nhóm?', action: 'Đổi dạng và xóa nội dung', cancel: 'Ở lại' })) return
    if (selectionSnapshot.current.group !== snapshot.group || selectionSnapshot.current.id !== snapshot.id) return
    const base = { ...group, questions: group.questions.slice(0, 1) }
    change(resetUnsavedQuestionType(base, 0, { ...next, position: 1 }, data.data?.types.find(type => type.code === next.question_type)))
    setIndex(0); setLevels([next.jlpt_level]); setTemplateRevision(value => value + 1)
  }
  function sharedChange(next: BankGroupInput) {
    if (next.questions.length > (group?.questions.length ?? 0)) setLevels(old => [...old, ...next.questions.slice(old.length).map(q => q.jlpt_level)])
    change(next)
  }
  function addQuestion() {
    if (!group || !canAddQuestion) return
    const next = current ? { ...structuredClone(current), prompt: textDocument(), target_ref_id: null,
      options: current.options.map(option => option.presentation === 'number_only' ? { ...option } : { ...option, content: textDocument() }) } : newQuestion()
    setLevels(old => [...old, old[index] ?? null])
    change({ ...group, questions: [...group.questions, { ...next, position: group.questions.length + 1 }] }); setIndex(group.questions.length)
  }
  function move(to: number) { if (group) { setLevels(old => reorder(old, index, to)); change({ ...group, questions: reorder(group.questions, index, to).map((q, i) => ({ ...q, position: i + 1 })) }); setIndex(to) } }
  async function removeQuestion() {
    if (!group || !await confirm(`Xóa câu ${index + 1} khỏi nhóm?`)) return
    setLevels(old => old.filter((_, i) => i !== index))
    change({ ...group, questions: group.questions.filter((_, i) => i !== index).map((q, i) => ({ ...q, position: i + 1 })) }); setIndex(Math.max(0, index - 1))
  }
  async function back() { if (!dirty || await confirm('Các thay đổi chưa lưu sẽ bị bỏ khi bạn rời trang.', { title: 'Bạn chưa lưu thay đổi', action: 'Bỏ thay đổi và rời', cancel: 'Ở lại' })) navigate('/app/bank') }
  function focusIssue(issue: AuthoringIssue) {
    const match = /^q-(\d+)-/.exec(issue.field)
    if (match) setIndex(Number(match[1]))
    requestAnimationFrame(() => requestAnimationFrame(() => {
      const fieldId = common && /^q-\d+-(type|topic)$/.test(issue.field) ? issue.field.replace(/^q-\d+-/, 'q-0-') : issue.field
      const target = document.getElementById(fieldId), details = target?.closest('details')
      if (details) details.open = true
      target?.scrollIntoView({ block: 'center' }); target?.focus()
    }))
  }
  function prepareQuestion(q: BankQuestionInput) {
    const catalogType = data.data?.types.find(type => type.code === q.question_type), family = authoringPolicy(catalogType).family
    return family === 'composition' ? prepareCompositionQuestion(q, newCompositionIds, catalogType?.option_count) : prepareTextQuestion(q, catalogType?.option_count)
  }
  async function save(intent?: 'draft' | 'active') {
    if (!group || locked || !data.data) return
    const base = compact ? prepareIndividualSave(group, selectedType) : group
    const input: BankGroupInput = { ...base,
      is_active: intent ? intent === 'active' : group.is_active,
      questions: group.questions.map(q => {
        const normalized = prepareQuestion(q)
        return intent ? { ...normalized, is_active: intent === 'active' } : normalized
      }),
    }
    const found = [...authoringIssues(input, data.data.types, data.data.topics), ...groupMaterialIssues(input, selectedType)].map(issue => individualListening && issue.field === 'shared' ? { ...issue, field: 'q-0-prompt' } : issue)
    input.questions.forEach((q, i) => { const catalogType = data.data!.types.find(type => type.code === q.question_type), family = authoringPolicy(catalogType).family; if (family === 'text') found.push(...ordinaryTextIssues(q, i, catalogType?.option_count, input.is_active && q.is_active)); if (family === 'composition') found.push(...contentOptionIssues(q, i, catalogType?.option_count, input.is_active && q.is_active, 'fragment')); if (catalogType && !['text', 'composition'].includes(family)) found.push(...groupQuestionIssues(q, i, catalogType, input.is_active && q.is_active)) })
    levels.forEach((level, i) => { if (level && (input.questions[i]?.jlpt_level !== level || !input.questions[i]?.question_type)) found.push({ field: `q-${i}-type`, message: `Câu ${i + 1}: hãy chọn dạng câu phù hợp với trình độ và chủ đề.` }) })
    if (!validEditorInput(input) && !found.length) found.push({ field: 'shared', message: 'Kiểm tra thứ tự câu, ngữ liệu và đáp án trước khi lưu.' })
    if (found.length) { setIssues(found); focusIssue(found[0]); return }
    const result = await ops.write(() => id ? window.desktop.updateBankGroup({ group_id: id, group: input }) : window.desktop.createBankGroup({ group: input }))
    if (!result) return
    const name = compact ? 'câu hỏi' : kind === 'group' ? 'nhóm' : 'nội dung'
    toast.success(result.created_version ? `Đã tạo phiên bản ${name} #${result.group_id}; các đề thi cũ giữ nguyên.` : `Đã lưu ${name} #${result.group_id}.`)
    setDirty(false); navigate(`/app/bank/groups/${result.group_id}`, { replace: true }); if (id === result.group_id) data.reload()
  }
  const groupDifficulty = group && <div className="min-w-0"><EditorSelect id="group-difficulty" label="Độ khó nhóm" invalid={issues.some(issue => issue.field === 'group-difficulty')} value={group.difficulty === null ? 'none' : String(group.difficulty)} options={[{ value: 'none', label: 'Chưa gắn' }, ...[1, 2, 3, 4, 5].map(n => ({ value: String(n), label: `Mức ${n}` }))]} onChange={value => change({ ...group, difficulty: value === 'none' ? null : Number(value) as Difficulty })}/><FieldFeedback issues={issues} field="group-difficulty"/></div>
  const shared = group && <SharedMaterialsEditor group={group} type={selectedType} issues={issues} onChange={sharedChange} onPick={pick} onQuestionSelect={setIndex} />
  return <>
    <div data-slot="bank-editor-header" className="pb-4">
      <PageHeader compact title={id ? `${compact ? (individualListening ? 'Câu nghe' : 'Câu đơn') : 'Nhóm câu hỏi'} #${id}` : !selectedType ? 'Thêm câu hỏi' : compact ? (individualListening ? 'Thêm câu nghe' : 'Thêm câu đơn') : 'Thêm nhóm câu hỏi'} description={dirty ? 'Có thay đổi chưa lưu' : 'Soạn nội dung, chọn đáp án và kiểm tra trước khi lưu.'} actions={<div className="flex flex-wrap items-center gap-2">
        <Button variant="ghost" onClick={back}>Danh sách câu hỏi</Button><Button variant="outline" onClick={event => { dialogOpener.current = event.currentTarget; setPreview(true) }} disabled={!group}>Xem trước nội dung</Button>
      </div>} />
    </div>
    <ReadStatus loading={data.loading&&!data.data} error={data.error} retry={data.reload} />
    {issues.length > 0 && <div role="alert" className="mb-4 space-y-2 rounded-xl border border-destructive/30 bg-destructive/5 p-4 text-sm"><p className="font-medium">Kiểm tra trước khi lưu</p>{issues.map((issue, i) => <button type="button" key={i} className="block text-left text-destructive underline underline-offset-4" onClick={() => focusIssue(issue)}>{issue.message}</button>)}</div>}
    {group && data.data && <>
      <div className="min-w-0">
        <fieldset id="bank-edit" disabled={locked} className="min-w-0 space-y-5 disabled:opacity-70">
          {!compact && <section className={`${panel} space-y-4`}>
            {common && <QuestionMetadataFields question={group.questions[0]} index={0} types={data.data.types} topics={data.data.topics} level={levels[0] ?? null} onLevelChange={level => setLevels(old => old.map(() => level))} issues={issues} onChange={groupMetadata} onTypeChange={next => void groupType(next)} hideDifficulty trailingField={groupDifficulty}/>}
            {!common && <p className="text-sm text-muted-foreground">Nhóm cũ có phân loại khác nhau. Kiểm tra phân loại trong từng câu.</p>}
            <h3 className="font-semibold">Nhóm câu hỏi</h3>
            <div className="flex flex-wrap gap-2" role="group" aria-label="Danh sách câu trong nhóm">{group.questions.map((q, i) => <Button type="button" key={i} size="sm" variant={index === i ? 'default' : 'outline'} aria-pressed={index === i} onClick={() => setIndex(i)}>Câu {q.position}</Button>)}{canAddQuestion && <Button type="button" size="sm" variant="outline" onClick={addQuestion}>Thêm câu hỏi</Button>}</div>
          </section>}
          {!common && current && <section className={panel} data-slot="bank-question-classification">
            <QuestionMetadataFields question={current} index={index} topics={data.data.topics} types={data.data.types} level={levels[index] ?? null} onLevelChange={level => setLevels(old => old.map((value, i) => i === index ? level : value))} issues={issues} onChange={question} onTypeChange={next => void selectType(next)} hideDifficulty={!compact} trailingField={!compact ? groupDifficulty : undefined}/>
          </section>}
          {!shortReading && (!compact || selectedType?.category === 'reading') && (!levels[0] || selectedType) && <div className={panel}>{shared}{compact && canAddQuestion && selectedType?.category === 'reading' && <Button type="button" variant="outline" className="mt-4" onClick={addQuestion}>Thêm câu hỏi cho bài đọc</Button>}</div>}
          {current && <section className={panel}>
            {!compact && <div className="mb-5 flex flex-wrap items-center justify-between gap-2 border-b pb-3"><h3 className="font-semibold">Câu {index + 1}</h3><div className="flex flex-wrap items-center gap-1"><Button type="button" size="sm" variant="ghost" disabled={!index} onClick={() => move(index - 1)}>Lên</Button><Button type="button" size="sm" variant="ghost" disabled={index === group.questions.length - 1} onClick={() => move(index + 1)}>Xuống</Button><Button type="button" size="sm" variant="ghost" disabled={group.questions.length <= 1} onClick={removeQuestion}>Xóa câu</Button></div></div>}
            <QuestionAuthor key={`${id}:${index}:${templateRevision}`} group={group} index={index} topics={data.data.topics} types={data.data.types} level={levels[index] ?? null} onLevelChange={level => setLevels(old => old.map((value, i) => i === index ? level : value))} issues={issues} onChange={question} onTypeChange={next => void selectType(next)} metadataMode={compact ? 'none' : 'difficulty'} beforeContent={shortReading ? <ShortReadingPassage group={group} issues={issues} onChange={sharedChange} onPick={pick}/> : undefined} onPick={pick} />
          </section>}
          <QuestionInstructions key={`instructions-${id ?? 'new'}-${templateRevision}`} fallbackId={compact && selectedType?.category !== 'reading' && !group.stimuli.length ? 'shared' : undefined} single={compact} value={group.instructions} onPick={pick} onChange={instructions => change({ ...group, instructions })}/>
          {compact && selectedType?.category !== 'reading' && group.stimuli.length > 0 && <details className={`${panel} space-y-4`} data-slot="single-attached-materials"><summary className="cursor-pointer text-sm font-semibold">Ngữ liệu đang gắn ({group.stimuli.length})</summary><SharedMaterialsEditor group={group} type={selectedType} issues={issues} onChange={change} onPick={pick} allowAdd={false} heading="Nội dung đính kèm"/></details>}
          {(listening || group.transcript !== null) && <details className={`${panel} space-y-4`} data-slot="bank-transcript"><summary className="cursor-pointer text-sm font-semibold">Lời thoại (chỉ admin thấy)</summary><textarea aria-label="Lời thoại" className={field} rows={4} value={group.transcript ?? ''} onChange={event => change({ ...group, transcript: event.target.value || null })}/></details>}
          <div className="flex flex-wrap items-center justify-between gap-4 border-t pt-5" data-slot="text-save-actions"><span className="text-sm text-muted-foreground">{group.is_active ? 'Đang sử dụng' : 'Bản nháp'}</span><div className="flex flex-wrap gap-2"><Button type="button" variant="outline" disabled={locked} onClick={() => void save('draft')}>Lưu nháp</Button><Button type="button" disabled={locked} onClick={() => void save('active')}>{ops.pending ? 'Đang lưu…' : 'Lưu và sử dụng'}</Button></div></div>
        </fieldset>
      </div>
    </>}
    <Dialog open={!!picker} onOpenChange={open => { if (!open) setPicker(null) }}><DialogContent onCloseAutoFocus={restoreFocus} className="max-h-[90vh] max-w-4xl overflow-y-auto"><DialogHeader><DialogTitle>Chọn media</DialogTitle><DialogDescription>Chọn phiên bản có sẵn hoặc tải tệp mới. Tệp cũ được giữ nguyên.</DialogDescription></DialogHeader>{picker && <AssetsPanel kind={picker.kind} onChoose={asset => { picker.accept(asset.id); setPicker(null) }} />}</DialogContent></Dialog>
    <Dialog open={preview} onOpenChange={setPreview}><DialogContent onCloseAutoFocus={restoreFocus} className="max-h-[90vh] max-w-3xl overflow-y-auto"><DialogHeader><DialogTitle>{compact ? 'Xem trước câu hỏi' : 'Xem trước nhóm'}</DialogTitle><DialogDescription>Nội dung của câu đang chọn và ngữ liệu chung.</DialogDescription></DialogHeader>{preview && group && <GroupPreview group={{ ...group, questions: group.questions.map(prepareQuestion) }} index={index} />}</DialogContent></Dialog>
  </>
}
