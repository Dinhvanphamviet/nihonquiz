import { useBankConfirm } from '../bankConfirm'
import { EditorSelect } from '../editorSelect'
import { applyOptionTemplate } from '../../model/authoringOptions'
import { QuestionPrompt } from './questionPrompt'
import { ImageChoicesEditor, NumberedChoicesEditor } from './choicesEditors'
import type { QuestionEditorProps } from './types'

export function ListeningChoiceEditor(props: QuestionEditorProps) {
  const confirm = useBankConfirm()
  const { group, index, type, policy, onChange } = props, q = group.questions[index]
  const mode = q.options.every(option => option.presentation === 'number_only') ? 'number_only' : q.options.every(option => option.presentation === 'content') ? 'content' : 'mixed'
  return <>
    <QuestionPrompt {...props} heading="Câu hỏi và âm thanh" tools={[]} />
    {policy.variant === 'integrated' && <EditorSelect id={`q-${index}-choice-mode`} label={`Cách hiển thị lựa chọn câu ${index + 1}`} value={mode} options={[{ value: 'content', label: 'Hiển thị chữ / ảnh' }, { value: 'number_only', label: 'Phương án trong audio, chỉ hiện số' }, ...(mode === 'mixed' ? [{ value: 'mixed', label: 'Giữ cách hiển thị hỗn hợp hiện tại' }] : [])]} onChange={async value => {
      if (value === 'mixed' || !type) return
      if ((value === 'number_only' || q.options.length > type.option_count) && !await confirm(value === 'number_only' ? 'Chuyển sang phương án trong audio sẽ bỏ nội dung chữ/ảnh của các lựa chọn. Tiếp tục?' : 'Các lựa chọn dư sẽ bị bỏ. Tiếp tục?')) return
      onChange(applyOptionTemplate(q, type.option_count, value as 'content' | 'number_only'))
    }} />}
    {mode === 'number_only' ? <NumberedChoicesEditor {...props} /> : <ImageChoicesEditor {...props} />}
  </>
}
