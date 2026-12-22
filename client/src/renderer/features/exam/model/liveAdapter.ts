import type { DesktopAPI } from '@shared/desktop'
import { allPages } from '@/features/rooms/model/catalog'
import { unwrap } from '@/features/rooms/model/store'
import type { ExamUiAdapter } from './types'
import { AssetDownloadQueue } from './assetDownloadQueue'
import { PracticeStartRecovery } from '@/features/practice/model/practiceStartRecovery'

function examId(value: string): number {
  const id = Number(value)
  if (!/^[1-9]\d*$/.test(value) || !Number.isSafeInteger(id)) throw new Error('Mã bài thi không hợp lệ.')
  return id
}

export function createLiveExamAdapter(api: DesktopAPI): ExamUiAdapter {
  const downloads = new AssetDownloadQueue()
  const practice = new PracticeStartRecovery(api)
  return {
    async getRoomCreationCatalog() {
      const topics = await allPages(offset => unwrap(api.listTopics({ offset, limit: 100 })), () => true)
      return { topics }
    },
    getAvailableRoomTypes: (jlpt_level, topic_id) =>
      allPages(offset => unwrap(api.listQuestionTypes({ jlpt_level, topic_id, offset, limit: 100 })), () => true),
    async startPractice(config) {
      const { exam, server_time } = await practice.start(config)
      return { id: String(exam.exam_id), session: { exam, server_time, room_code: null } }
    },
    recoverPracticeStart: () => practice.recover(),
    async getExamState(id) {
      const exam_id = examId(id)
      const { exam, server_time } = await unwrap(api.getExam({ exam_id }))
      const room_code = exam.mode === 'room' ? (await unwrap(api.getRoom({ exam_id }))).room.room_code : null
      return { exam, server_time, room_code }
    },
    getExamAnswers: (id, answers_revision, after_position) =>
      unwrap(api.getExamAnswers({ exam_id: examId(id), answers_revision, after_position })),
    getExamSection: (id, section_position, after_group_position) =>
      unwrap(api.getExamSection({ exam_id: examId(id), section_position, after_group_position })),
    async getExamAsset(id, assetId, metadata, review, signal) {
      if (!metadata || metadata.id !== assetId) throw new Error('Thiếu thông tin tệp trong đề thi.')
      const bytes = await downloads.run(() => unwrap(api.downloadAsset({
        exam_id: examId(id), asset_id: assetId, byte_size: metadata.byte_size, sha256: metadata.sha256, ...(review ? { review } : {}),
      })), signal)
      signal?.throwIfAborted()
      return { metadata, url: URL.createObjectURL(new Blob([new Uint8Array(bytes)], { type: metadata.media_type })) }
    },
    saveExamAnswer(id, position, selected) {
      const input = { exam_id: examId(id), position }
      return selected === null ? unwrap(api.clearAnswer(input))
        : unwrap(api.updateAnswer({ ...input, selected_option_position: selected }))
    },
    async submitExam(id) { return (await unwrap(api.submitExam({ exam_id: examId(id) }))).result },
    getRoomDetails: id => unwrap(api.getRoom({ exam_id: examId(id) })),
    getRoomResults: (id, offset) => unwrap(api.getRoomResults({ exam_id: examId(id), offset, limit: 100 })),
    subscribeRoomChanges(listener) {
      const notify = ({ exam_id }: { exam_id: number }) => listener(String(exam_id))
      const off = [api.onExamStarted(notify), api.onExamClosed(notify), api.onSectionChanged(notify),
        api.onRoomUpdated(notify), api.onAttemptSubmitted(({ result }) => notify(result))]
      return () => off.forEach(unsubscribe => unsubscribe())
    },
    dispose() { downloads.dispose() },
  }
}
