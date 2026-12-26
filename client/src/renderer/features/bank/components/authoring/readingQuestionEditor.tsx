import { QuestionPrompt } from './questionPrompt'
import { ImageChoicesEditor } from './choicesEditors'
import type { QuestionEditorProps } from './types'

export function ReadingQuestionEditor(props: QuestionEditorProps) {
  return <>
    <QuestionPrompt {...props} heading={props.policy.variant === 'comparison' ? 'Câu hỏi đối chiếu các đoạn đọc' : props.policy.variant === 'information' ? 'Thông tin cần tìm trong tài liệu' : 'Câu hỏi về bài đọc'} tools={['marked_text']} />
    <ImageChoicesEditor {...props} />
  </>
}
