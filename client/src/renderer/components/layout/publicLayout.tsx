import { Button } from "@/components/ui/button";
import { Settings } from "lucide-react";
import { Navigate, Outlet } from "react-router";

import { useConnection } from "@/app/providers";
import { useAuth } from "@/features/auth/hooks/useAuth";
import { AuthNotice } from "./authNotice";

export function PublicLayout() {
  const { openConnectionSettings } = useConnection();
  const auth = useAuth();
  if (!auth.loading && auth.state.status === 'authenticated') return <Navigate to="/app" replace />;

  return (
    <div data-slot="public-layout" className="flex h-dvh min-h-0 min-w-0 w-full flex-col overflow-hidden bg-[#f8f6f2] text-[#292725]">
      <header className="h-16 w-full shrink-0 border-b border-[#e3dfd8] bg-[#fcfbf8]">
        <div className="flex h-full w-full items-center justify-between px-6 xl:px-8">
          <div className="flex items-center gap-2.5">
            <span className="grid size-8 shrink-0 place-items-center rounded-lg bg-[#a53a3d] text-[15px] font-bold text-white sm:size-9 sm:text-base">
              日
            </span>
            <span className="text-lg font-bold tracking-[-0.035em] sm:text-xl">
              Nihon<span className="text-[#a53a3d]">Quiz</span>
            </span>
          </div>
          <Button variant="ghost" size="icon"
            type="button"
            aria-label="Mở Cài đặt"
            title="Cài đặt"
            onClick={openConnectionSettings}
            className="grid size-9 shrink-0 place-items-center rounded-lg text-[#6f6964] transition-colors hover:bg-[#f0eee9] hover:text-[#96383b] focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35"
          >
            <Settings className="size-[18px]" strokeWidth={1.8} />
          </Button>
        </div>
      </header>

      <AuthNotice />
      <main className="min-h-0 flex-1 overflow-x-hidden overflow-y-auto">
        <Outlet />
      </main>
    </div>
  );
}
