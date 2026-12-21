import { HashRouter, Navigate, Route, Routes } from 'react-router'
import { lazy, Suspense } from 'react'
import { AppProviders } from './providers'
import { PublicLayout } from '@/components/layout/publicLayout'
import { AppLayout } from '@/components/layout/appLayout'
import { LoginPage } from '@/features/auth/pages/loginPage'
import { RegisterPage } from '@/features/auth/pages/registerPage'
import { HomePage } from '@/features/home/pages/homePage'
import { FeaturePendingPage } from '@/features/home/pages/featurePendingPage'
import { RoomsPage } from '@/features/rooms/pages/roomsPage'
import { CreateRoomPage } from '@/features/rooms/pages/createRoomPage'
import { RoomLobbyPage } from '@/features/rooms/pages/roomLobbyPage'

import { BankLayout } from '@/features/bank/model/useBank'

const ExamHistoryPage = lazy(() => import('@/features/history/pages/ExamHistoryPage').then(module => ({ default: module.ExamHistoryPage })))

const BankPage = lazy(() => import('@/features/bank/pages/bankPage').then(module => ({ default: module.BankPage })))


const AssetsPage = lazy(() => import('@/features/bank/pages/assetsPage').then(module => ({ default: module.AssetsPage })))

const GroupEditorPage = lazy(() => import('@/features/bank/pages/groupEditorPage').then(module => ({ default: module.GroupEditorPage })))

const WelcomePage = lazy(() => import('@/features/auth/pages/welcomePage').then(module => ({ default: module.WelcomePage })))

export default function App() {
  return <AppProviders><HashRouter><Routes>
    <Route element={<PublicLayout />}>
      <Route index element={<Suspense fallback={<p role="status">Đang tải…</p>}><WelcomePage /></Suspense>} />
      <Route path="login" element={<LoginPage />} />
      <Route path="register" element={<RegisterPage />} />
    </Route>
    <Route path="app" element={<AppLayout />}>
      <Route index element={<HomePage />} />
      <Route path="practice" element={<FeaturePendingPage title="Luyện tập" />} />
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
