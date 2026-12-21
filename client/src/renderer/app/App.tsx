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

const ExamHistoryPage = lazy(() => import('@/features/history/pages/ExamHistoryPage').then(module => ({ default: module.ExamHistoryPage })))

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
      <Route path="history" element={<Suspense fallback={<p role="status">Đang tải lịch sử…</p>}><ExamHistoryPage /></Suspense>} />
    </Route>
    <Route path="*" element={<Navigate to="/" replace />} />
  </Routes></HashRouter></AppProviders>
}
