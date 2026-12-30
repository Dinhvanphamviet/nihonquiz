import { authoringPolicy } from '../model/authoringPolicy'
import { contentOptionIssues, ordinaryTextIssues, prepareTextQuestion } from '../model/simpleText'
import { newCompositionIds, prepareCompositionQuestion } from '../model/composition'
import { questionIssues, materialIssues } from '../model/questionAuthoring'
import { QuestionMetadataFields } from '../components/authoring/questionMetadataFields'
import { hasUnsavedTypeContent, resetUnsavedQuestionType } from '../model/newQuestionType'
import { useBankConfirm } from '../components/bankConfirm'
import { useEffect, useRef, useState } from 'react'
import { useNavigate, useParams } from 'react-router'
import { toast } from 'sonner'
import type { BankEntryInput, BankQuestionInput, JlptLevel } from '@shared/models'
import { Button } from '@/components/ui/button'
import { PageHeader } from '@/components/layout/pageHeader'
import { Dialog, DialogContent, DialogHeader, DialogTitle, DialogDescription } from '@/components/ui/dialog'
import { bankData, useBank, useBankRead } from '../model/useBank'
import { loadBankTopics } from '../model/catalog'
import { newEntry, prepareEntryEdit, validEditorInput } from '../model/editor'
import { authoringIssues, type AuthoringIssue } from '../model/authoring'
import type { PickMedia } from '../components/contentEditor'
import { QuestionAuthor } from '../components/questionAuthor'
import { QuestionPreview } from '../components/questionPreview'
import { QuestionMaterialsEditor } from '../components/authoring/questionMaterialsEditor'
import { ShortReadingPassage } from '../components/authoring/shortReadingPassage'
import { QuestionInstructions } from '../components/authoring/questionInstructions'
import { ReadStatus, field, panel } from '../components/common'
import { AssetsPanel } from './assetsPage'

const validationToastId = 'bank-question-validation'

export function QuestionEditorPage() {
  const confirm = useBankConfirm()
  const { questionId } = useParams(), navigate = useNavigate(), ops = useBank()
  const id = questionId ? Number(questionId) : null
  const data = useBankRead(async () => {
    if (id !== null && (!Number.isSafeInteger(id) || id < 1)) throw new Error('Mã câu hỏi không hợp lệ.')
    const [topics, catalog, detail] = await Promise.all([loadBankTopics(), bankData(window.desktop.getBankTypeCatalog({})), id ? bankData(window.desktop.getBankQuestion({ question_id: id })) : Promise.resolve(null)])
    if (!detail) return { topics, types: catalog.items, detail: null }
    return { topics, types: catalog.items, detail: detail.entry }
  }, [id])
  const [entry, setEntry] = useState<BankEntryInput | null>(null), [dirty, setDirty] = useState(false)
  const [level, setLevel] = useState<JlptLevel | null>(null)
  const [templateRevision, setTemplateRevision] = useState(0)
  const [issues, setIssues] = useState<AuthoringIssue[]>([])
  const [picker, setPicker] = useState<{ kind: 'image' | 'audio'; accept: (id: string) => void } | null>(null), [preview, setPreview] = useState(false)
  const dialogOpener = useRef<HTMLButtonElement | null>(null)
  const selectionSnapshot = useRef({ entry, id })
  selectionSnapshot.current = { entry, id }
  useEffect(() => {
    setEntry(null); setPicker(null); setPreview(false); setIssues([])
    toast.dismiss(validationToastId)
    return () => { toast.dismiss(validationToastId) }
  }, [id])
  useEffect(() => {
    if (!data.data) return
    const next = data.data.detail ? prepareEntryEdit(data.data.detail) : newEntry()
    setEntry(next)
    setLevel(next.question.jlpt_level)
    setDirty(false)
  }, [data.data])
  const locked = ops.pending || ops.uncertain || data.loading
  const current = entry?.question
  const selectedType = data.data?.types.find(type => type.code === current?.question_type)
  const shortReading = selectedType?.code === 'reading_short'
  const listening = selectedType?.category === 'listening'
  const editMaterials = !shortReading && (selectedType?.category === 'reading'
    || selectedType?.code === 'text_grammar' || selectedType?.code === 'listening_integrated')
  const pick: PickMedia = (kind, accept, opener) => { dialogOpener.current = opener ?? null; setPicker({ kind, accept }) }
  const restoreFocus = (event: { preventDefault: () => void }) => { event.preventDefault(); if (dialogOpener.current?.isConnected) dialogOpener.current.focus() }
  function change(next: BankEntryInput) {
    setEntry(next); setDirty(true); setIssues([])
    toast.dismiss(validationToastId)
  }
  function question(next: BankQuestionInput) {
    if (entry) change({ ...entry, question: next })
  }
  async function selectType(next: BankQuestionInput) {
    if (!entry || locked) return
    if (id !== null || current?.question_type === next.question_type) { question(next); return }

    const snapshot = selectionSnapshot.current
    if (hasUnsavedTypeContent(entry) && !await confirm(
      'Nội dung câu hỏi, các lựa chọn, hướng dẫn và ngữ liệu chưa lưu sẽ bị xóa để bắt đầu dạng mới.',
      { title: 'Đổi dạng câu hỏi?', action: 'Đổi dạng và xóa nội dung', cancel: 'Ở lại' },
    )) return
    if (selectionSnapshot.current.entry !== snapshot.entry || selectionSnapshot.current.id !== snapshot.id) return
    change(resetUnsavedQuestionType(entry, next, data.data?.types.find(type => type.code === next.question_type)))
    setTemplateRevision(value => value + 1)
  }
  async function back() { if (!dirty || await confirm('Các thay đổi chưa lưu sẽ bị bỏ khi bạn rời trang.', { title: 'Bạn chưa lưu thay đổi', action: 'Bỏ thay đổi và rời', cancel: 'Ở lại' })) navigate('/app/bank') }
  function focusIssue(issue: AuthoringIssue) {
    requestAnimationFrame(() => {
      const target = document.getElementById(issue.field), details = target?.closest('details')
      if (details) details.open = true
      target?.scrollIntoView({ block: 'center' }); target?.focus()
    })
  }
  function prepareQuestion(q: BankQuestionInput) {
    const catalogType = data.data?.types.find(type => type.code === q.question_type), family = authoringPolicy(catalogType).family
    return family === 'composition' ? prepareCompositionQuestion(q, newCompositionIds, catalogType?.option_count) : prepareTextQuestion(q, catalogType?.option_count)
  }
  async function save(intent: 'draft' | 'active') {
    if (!entry || !current || locked || !data.data) return
    const active = intent === 'active'
    const prepared = { ...prepareQuestion(current), is_active: active }
    // Ghi cùng mức khó vào bản ghi tương thích mà bộ ghép đề hiện tại đọc.
    const input: BankEntryInput = {
      ...entry, difficulty: prepared.difficulty, is_active: active, question: prepared,
    }
    const found = [
      ...authoringIssues(input, data.data.types, data.data.topics),
      ...materialIssues(input, selectedType),
    ].map(issue => listening && !editMaterials && issue.field === 'shared' ? { ...issue, field: 'q-0-prompt' } : issue)
    const family = authoringPolicy(selectedType).family
    if (family === 'text') {
      found.push(...ordinaryTextIssues(prepared, 0, selectedType?.option_count, active))
    } else if (family === 'composition') {
      found.push(...contentOptionIssues(prepared, 0, selectedType?.option_count, active, 'fragment'))
    } else if (selectedType) {
      found.push(...questionIssues(prepared, 0, selectedType, active))
    }
    if (level && (prepared.jlpt_level !== level || !prepared.question_type)) {
      found.push({ field: 'q-0-type', message: 'Hãy chọn dạng câu phù hợp với trình độ và chủ đề.' })
    }
    if (!validEditorInput(input) && !found.length) {
      found.push({ field: 'shared', message: 'Kiểm tra ngữ liệu và đáp án trước khi lưu.' })
    }
    if (found.length) {
      setIssues(found)
      toast.error('Kiểm tra trước khi lưu', {
        id: validationToastId,
        duration: 8000,
        description: <ul className="space-y-1">{found.map((issue, index) =>
          <li key={index}><button type="button" className="text-left underline underline-offset-4"
            onClick={() => focusIssue(issue)}>{issue.message}</button></li>)}</ul>,
      })
      focusIssue(found[0])
      return
    }
    toast.dismiss(validationToastId)
    const result = await ops.write(() => id
      ? window.desktop.updateBankQuestion({ question_id: id, entry: input })
      : window.desktop.createBankQuestion({ entry: input }))
    if (!result) return
    toast.success(result.created_version
      ? 'Đã tạo phiên bản câu hỏi #' + result.question_id + '. Đề đã tạo giữ nguyên.'
      : 'Đã lưu câu hỏi #' + result.question_id + '.')
    setDirty(false)
    navigate('/app/bank/questions/' + result.question_id, { replace: true })
    if (id === result.question_id) data.reload()
  }
  return <>
    <div data-slot="bank-editor-header" className="pb-4">
      <PageHeader compact title={id ? 'Câu hỏi #' + id : 'Thêm câu hỏi'} description={dirty ? 'Có thay đổi chưa lưu' : 'Soạn nội dung, chọn đáp án và kiểm tra trước khi lưu.'} actions={<div className="flex flex-wrap items-center gap-2">
        <Button variant="ghost" onClick={back}>Danh sách câu hỏi</Button><Button variant="outline" onClick={event => { dialogOpener.current = event.currentTarget; setPreview(true) }} disabled={!entry}>Xem trước nội dung</Button>
      </div>} />
    </div>
    <ReadStatus loading={data.loading&&!data.data} error={data.error} retry={data.reload} />
    {entry && current && data.data && <>
      <div className="min-w-0">
        <fieldset id="bank-edit" disabled={locked} className="min-w-0 space-y-5 disabled:opacity-70">
          <section className={panel} data-slot="bank-question-classification">
            <QuestionMetadataFields question={current} index={0} topics={data.data.topics}
              types={data.data.types} level={level} onLevelChange={setLevel}
              issues={issues} onChange={question} onTypeChange={next => void selectType(next)} />
          </section>
          {editMaterials && <div className={panel}>
            <QuestionMaterialsEditor entry={entry} type={selectedType} issues={issues} onChange={change}
              onPick={pick} heading="Ngữ liệu của câu hỏi" />
          </div>}
          <section className={panel}>
            <QuestionAuthor key={id + ':' + templateRevision} entry={entry} index={0}
              types={data.data.types} level={level} issues={issues} onChange={question} onPick={pick}
              beforeContent={shortReading ? <ShortReadingPassage entry={entry} issues={issues}
                onChange={change} onPick={pick} /> : undefined} />
          </section>
          <QuestionInstructions key={(id ?? 'new') + ':' + templateRevision}
            fallbackId={!editMaterials && !shortReading && !entry.stimuli.length ? 'shared' : undefined}
            value={entry.instructions} onPick={pick} onChange={instructions => change({ ...entry, instructions })} />
          {!editMaterials && !shortReading && entry.stimuli.length > 0 &&
            <details className={panel + ' space-y-4'} data-slot="single-attached-materials">
              <summary className="cursor-pointer text-sm font-semibold">Ngữ liệu đính kèm ({entry.stimuli.length})</summary>
              <QuestionMaterialsEditor entry={entry} type={selectedType} issues={issues} onChange={change}
                onPick={pick} allowAdd={false} heading="Nội dung đính kèm" />
            </details>}
          <div className="flex flex-wrap items-center justify-between gap-4 border-t pt-5" data-slot="text-save-actions"><span className="text-sm text-muted-foreground">{entry.is_active ? 'Đang sử dụng' : 'Bản nháp'}</span><div className="flex flex-wrap gap-2"><Button type="button" variant="outline" disabled={locked} onClick={() => void save('draft')}>Lưu nháp</Button><Button type="button" disabled={locked} onClick={() => void save('active')}>{ops.pending ? 'Đang lưu…' : 'Lưu và sử dụng'}</Button></div></div>
        </fieldset>
      </div>
    </>}
    <Dialog open={!!picker} onOpenChange={open => { if (!open) setPicker(null) }}><DialogContent onCloseAutoFocus={restoreFocus} className="max-h-[90vh] max-w-4xl overflow-y-auto"><DialogHeader><DialogTitle>Chọn media</DialogTitle><DialogDescription>Chọn phiên bản có sẵn hoặc tải tệp mới. Tệp cũ được giữ nguyên.</DialogDescription></DialogHeader>{picker && <AssetsPanel kind={picker.kind} onChoose={asset => { picker.accept(asset.id); setPicker(null) }} />}</DialogContent></Dialog>
    <Dialog open={preview} onOpenChange={setPreview}><DialogContent onCloseAutoFocus={restoreFocus} className="max-h-[90vh] max-w-3xl overflow-y-auto"><DialogHeader><DialogTitle>Xem trước câu hỏi</DialogTitle><DialogDescription>Nội dung và ngữ liệu của câu hỏi.</DialogDescription></DialogHeader>{preview && entry && <QuestionPreview entry={{ ...entry, question: prepareQuestion(entry.question) }} index={0} />}</DialogContent></Dialog>
  </>
}
