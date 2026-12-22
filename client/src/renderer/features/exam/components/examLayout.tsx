import { Navigate, Outlet } from "react-router";
import { useAuth } from "@/features/auth/hooks/useAuth";
import { PageSkeleton } from "@/components/layout/pageSkeleton";
import { LoaderCircle } from "lucide-react";

export function ExamLayout() {
  const { state, loading } = useAuth();
  if (state.status === "restoring")
    return <main data-slot="exam-layout" className="flex min-h-dvh w-full items-center justify-center bg-[#f7f5f1] px-5 py-8 text-[#292725]">
      <div role="status" aria-live="polite" className="flex w-full max-w-md flex-col items-center gap-4 text-center">
        <LoaderCircle aria-hidden="true" className="size-9 animate-spin text-[#a53a3d] motion-reduce:animate-none" />
        <p className="text-base font-semibold leading-7 sm:text-lg">Đang kết nối lại và khôi phục bài thi từ máy chủ…</p>
      </div>
    </main>;
  if (loading) return <div className="flex min-h-dvh flex-col bg-[#f7f5f1] p-6"><PageSkeleton layout="exam" label="Đang tải bài thi" /></div>;
  if (state.status !== "authenticated") return <Navigate to="/login" replace />;
  return (
    <div data-slot="exam-layout" className="flex h-dvh min-w-0 flex-col overflow-hidden bg-[#f7f5f1] text-[#292725]">
      <main aria-label="Màn làm bài" className="min-h-0 flex-1 overflow-y-auto [scrollbar-gutter:stable] px-8 py-6 max-[1100px]:px-4 [@media(max-height:800px)]:py-4">
        <div data-slot="app-content" className="flex h-full min-h-0 w-full min-w-0 flex-col">
          <Outlet />
        </div>
      </main>
    </div>
  );
}
