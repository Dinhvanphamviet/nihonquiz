import { createContext, useContext, useMemo, type ReactNode } from 'react'
import { useAuth } from '@/features/auth/hooks/useAuth'
import { createPreviewAdapter, isPreviewExam } from './previewAdapter'
import type { ExamUiAdapter } from './types'
export type { ExamSession, ExamUiAdapter } from './types'
export type { ExamGroup } from '@shared/models'
export { ExamTimer } from '../components/examTimer'

export function createExamUiGateway(preview: ExamUiAdapter, live?: ExamUiAdapter): ExamUiAdapter & { previewOnly: boolean } {
  const unavailable = () => { throw new Error('Màn hình làm bài đang chờ kết nối dữ liệu.') }
  const adapter = (id: string) => isPreviewExam(id) ? preview : live ?? unavailable()
  return {
    previewOnly: !live,
    getRoomCreationCatalog: () => (live ?? preview).getRoomCreationCatalog(),
    getAvailableRoomTypes: (level, topic) => (live ?? preview).getAvailableRoomTypes(level, topic),
    startPractice: config => (live ?? preview).startPractice(config),
    recoverPracticeStart: () => (live ?? preview).recoverPracticeStart?.() ?? Promise.resolve({ checked: false, items: [] }),
    getExamState: id => Promise.resolve().then(() => adapter(id).getExamState(id)),
    getExamAnswers: (id, revision, after) => adapter(id).getExamAnswers(id, revision, after),
    getExamSection: (id, section, after) => adapter(id).getExamSection(id, section, after),
    getExamAsset: (id, asset, metadata, review, signal) => adapter(id).getExamAsset(id, asset, metadata, review, signal),
    saveExamAnswer: (id, position, selected) => adapter(id).saveExamAnswer(id, position, selected),
    submitExam: id => adapter(id).submitExam(id),
    getRoomDetails: id => Promise.resolve().then(() => adapter(id).getRoomDetails(id)),
    getRoomResults: (id, offset) => adapter(id).getRoomResults(id, offset),
    subscribeRoomChanges: listener => { const first = preview.subscribeRoomChanges(listener), second = live?.subscribeRoomChanges(listener); return () => { first(); second?.() } },
    dispose: () => { preview.dispose(); live?.dispose() },
  }
}
function ScopedChildren({ children }: { children: ReactNode }) { return <>{children}</> }
const Context = createContext<ReturnType<typeof createExamUiGateway> | null>(null)
/** The integration owner supplies liveAdapter after Main/IPC and recovery are connected. */
export function ExamUiProvider({ children, liveAdapter }: { children: ReactNode; liveAdapter?: ExamUiAdapter }) {
  const { state } = useAuth()
  const api = useMemo(() => createExamUiGateway(createPreviewAdapter(state.user?.id ?? 0), liveAdapter), [state.user?.id, liveAdapter])
  return <Context.Provider value={api}><ScopedChildren key={state.user?.id ?? "signed-out"}>{children}</ScopedChildren></Context.Provider>
}
export function useExamGateway() { const api = useContext(Context); if (!api) throw new Error('ExamUiProvider is required'); return api }
