import { HashRouter, Navigate, Route, Routes } from 'react-router'
import { lazy, Suspense } from 'react'
import { AppProviders } from './providers'
import { PublicLayout } from '@/components/layout/publicLayout'
import { AppLayout } from '@/components/layout/appLayout'
import { LoginPage } from '@/features/auth/pages/loginPage'
import { RegisterPage } from '@/features/auth/pages/registerPage'
import { HomePage } from '@/features/home/pages/homePage'
import { ExamLayout } from '@/features/exam/components/examLayout'
import { RoomsPage } from '@/features/rooms/pages/roomsPage'
import { CreateRoomPage } from '@/features/rooms/pages/createRoomPage'
import { RoomLobbyPage } from '@/features/rooms/pages/roomLobbyPage'

import { BankLayout } from '@/features/bank/model/useBank'

const ExamHistoryPage = lazy(() => import('@/features/history/pages/ExamHistoryPage').then(module => ({ default: module.ExamHistoryPage })))

const BankPage = lazy(() => import('@/features/bank/pages/bankPage').then(module => ({ default: module.BankPage })))


const AssetsPage = lazy(() => import('@/features/bank/pages/assetsPage').then(module => ({ default: module.AssetsPage })))

const GroupEditorPage = lazy(() => import('@/features/bank/pages/groupEditorPage').then(module => ({ default: module.GroupEditorPage })))

const WelcomePage = lazy(() => import('@/features/auth/pages/welcomePage').then(module => ({ default: module.WelcomePage })))

const PracticePage = lazy(() => import('@/features/practice/pages/practicePage').then(module => ({ default: module.PracticePage })))
const ExamPage = lazy(() => import('@/features/exam/pages/examPage').then(module => ({ default: module.ExamPage })))
const PracticeReviewPage = lazy(() => import('@/features/history/pages/PracticeReviewPage').then(module => ({ default: module.PracticeReviewPage })))
const ExamResultPage = lazy(() => import('@/features/results/pages/examResultPage').then(module => ({ default: module.ExamResultPage })))
const RoomResultsPage = lazy(() => import('@/features/results/pages/roomResultsPage').then(module => ({ default: module.RoomResultsPage })))

export default function App() {
  return <AppProviders><HashRouter><Routes>
    <Route element={<PublicLayout />}>
      <Route index element={<Suspense fallback={<p role="status">Đang tải…</p>}><WelcomePage /></Suspense>} />
      <Route path="login" element={<LoginPage />} />
      <Route path="register" element={<RegisterPage />} />
    </Route>
    <Route element={<ExamLayout />}>
      <Route path="/app/practice/:examId/exam" element={<Suspense fallback={<p role="status">Đang tải màn làm bài…</p>}><ExamPage /></Suspense>} />
      <Route path="/app/rooms/:examId/exam" element={<Suspense fallback={<p role="status">Đang tải màn làm bài…</p>}><ExamPage /></Suspense>} />
    </Route>
    <Route path="app" element={<AppLayout />}>
      <Route index element={<HomePage />} />
      <Route path="practice" element={<Suspense fallback={<p role="status">Đang tải luyện tập…</p>}><PracticePage /></Suspense>} />
      <Route path="practice/:examId/review" element={<Suspense fallback={<p role="status">Đang tải bài làm…</p>}><PracticeReviewPage /></Suspense>} />
      <Route path="rooms/:examId/review" element={<Suspense fallback={<p role="status">Đang tải bài làm…</p>}><PracticeReviewPage /></Suspense>} />
      <Route path="practice/:examId/result" element={<Suspense fallback={<p role="status">Đang tải kết quả…</p>}><ExamResultPage /></Suspense>} />
      <Route path="rooms/:examId/result" element={<Suspense fallback={<p role="status">Đang tải kết quả…</p>}><ExamResultPage /></Suspense>} />
      <Route path="rooms/:examId/results" element={<Suspense fallback={<p role="status">Đang tải kết quả…</p>}><RoomResultsPage /></Suspense>} />
      <Route path="rooms" element={<RoomsPage />} />
      <Route path="rooms/create" element={<CreateRoomPage />} />
      <Route path="rooms/:examId" element={<RoomLobbyPage />} />
      <Route path="bank" element={<BankLayout />}>
        <Route index element={<Suspense fallback={<p role="status">Đang tải kho…</p>}><BankPage /></Suspense>} />
        <Route path="topics" element={<Navigate to="/app/bank" replace />} />
        <Route path="assets" element={<Suspense fallback={<p role="status">Đang tải media…</p>}><AssetsPage /></Suspense>} />
        <Route path="questions/new" element={<Suspense fallback={<p role="status">Đang tải cấu hình…</p>}><GroupEditorPage key="single" initialMode="single" /></Suspense>} />
        <Route path="groups/new" element={<Suspense fallback={<p role="status">Đang tải cấu hình…</p>}><GroupEditorPage key="group" /></Suspense>} />
        <Route path="groups/:groupId" element={<Suspense fallback={<p role="status">Đang tải nhóm…</p>}><GroupEditorPage /></Suspense>} />
      </Route>
      <Route path="history" element={<Suspense fallback={<p role="status">Đang tải lịch sử…</p>}><ExamHistoryPage /></Suspense>} />
    </Route>
    <Route path="*" element={<Navigate to="/" replace />} />
  </Routes></HashRouter></AppProviders>
}
