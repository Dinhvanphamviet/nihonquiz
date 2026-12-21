import { ArrowRight, BookOpenCheck, UsersRound } from "lucide-react";
import { useNavigate } from "react-router";

import { Button } from "@/components/ui/button";
import { PageHeader } from "@/components/layout/pageHeader";
import { ResumeExams } from "../components/resumeExams";
import { useAuth } from "@/features/auth/hooks/useAuth";

export function HomePage() {
  const { state } = useAuth();
  const navigate = useNavigate();
  const displayName = state.user?.display_name ?? "";

  return (
    <div data-slot="home-page" className="@container min-w-0">
      <PageHeader
        compact
        eyebrow="こんにちは"
        titleId="home-greeting"
        title={`Xin chào, ${displayName}`}
        description="Chọn chế độ phù hợp để bắt đầu ôn luyện tiếng Nhật."
      />

      {state.user && typeof window.desktop.getExam === "function" &&
        <ResumeExams key={state.user.id} userId={state.user.id} />}

      <section aria-label="Bắt đầu học" className="mt-6 grid grid-cols-1 items-stretch gap-4 @min-[620px]:grid-cols-2 @min-[1100px]:gap-6">
        <Button
          type="button"
          onClick={() => navigate("/app/practice")}
          data-slot="home-action"
          className="group flex h-auto items-start justify-start gap-0 whitespace-normal font-normal min-w-0 min-h-[240px] @min-[1100px]:min-h-[280px] flex-col rounded-2xl border border-[#a53a3d] bg-[#a53a3d] p-5 @min-[900px]:p-6 @min-[1400px]:p-8 text-left text-white transition-colors hover:bg-[#8e3034] focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/40 focus-visible:ring-offset-2"
        >
          <span className="grid size-11 place-items-center rounded-xl bg-white/14">
            <BookOpenCheck className="size-5" strokeWidth={1.8} />
          </span>
          <span className="mt-5 @min-[1100px]:mt-7 text-lg font-bold">Luyện tập cá nhân</span>
          <span className="mt-2 text-sm leading-6 text-white/78">
            Ôn luyện theo trình độ của bạn.
          </span>
          <span className="mt-auto flex items-center gap-2 pt-5 text-sm font-bold">
            Bắt đầu luyện tập
            <ArrowRight className="size-4 transition-transform group-hover:translate-x-1" />
          </span>
        </Button>

        <Button
          variant="outline"
          type="button"
          onClick={() => navigate("/app/rooms")}
          data-slot="home-action"
          className="group flex h-auto items-start justify-start gap-0 whitespace-normal font-normal min-w-0 min-h-[240px] @min-[1100px]:min-h-[280px] flex-col rounded-2xl border border-[#d9d5ce] bg-white p-5 @min-[900px]:p-6 @min-[1400px]:p-8 text-left transition-colors hover:border-[#bdb7b0] hover:bg-[#fdfcf9] focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35 focus-visible:ring-offset-2"
        >
          <span className="grid size-11 place-items-center rounded-xl bg-[#f0e4e2] text-[#96383b]">
            <UsersRound className="size-5" strokeWidth={1.8} />
          </span>
          <span className="mt-5 @min-[1100px]:mt-7 text-lg font-bold text-[#302d2b]">Phòng thi</span>
          <span className="mt-2 text-sm leading-6 text-[#746f69]">
            Tạo phòng hoặc tham gia thi cùng mọi người.
          </span>
          <span className="mt-auto flex items-center gap-2 pt-5 text-sm font-bold text-[#96383b]">
            Xem phòng thi
            <ArrowRight className="size-4 transition-transform group-hover:translate-x-1" />
          </span>
        </Button>
      </section>
    </div>
  );
}
