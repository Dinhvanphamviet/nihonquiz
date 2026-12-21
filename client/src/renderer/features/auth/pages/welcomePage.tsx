import { BarChart3, BookOpenCheck, UsersRound } from "lucide-react";
import { useNavigate } from "react-router";

import { Button } from "@/components/ui/button";
import { DemoQuestion } from "../components/DemoQuestion";
import { WelcomeBackground } from "../components/WelcomeBackground";
import "../components/welcome-page.css";

const highlights = [
  { icon: BookOpenCheck, text: "Luyện tập cá nhân từ N5 đến N1" },
  { icon: UsersRound, text: "Thi cùng mọi người qua phòng thi LAN" },
  { icon: BarChart3, text: "Xem kết quả và lịch sử làm bài" },
] as const;

export function WelcomePage() {
  const navigate = useNavigate();

  return (
    <div className="welcome-page relative isolate flex min-h-full w-full flex-col">
      <WelcomeBackground />
      <div className="welcome-content relative z-10 mx-auto flex w-full max-w-[1060px] flex-1 flex-col px-6 py-8 sm:px-8 lg:px-10">
        <div className="welcome-grid my-auto grid w-full grid-cols-1 items-center gap-8 min-[860px]:grid-cols-[minmax(0,1.06fr)_minmax(0,0.94fr)] min-[860px]:gap-9 lg:gap-12">
        <section className="welcome-intro min-w-0 max-w-[500px]">
          <p className="text-[11px] font-bold uppercase tracking-[0.16em] text-[#a53a3d]">
            Luyện tập & thi tiếng Nhật
          </p>
          <h1 className="mt-3 text-[clamp(1.875rem,2.7vw,2.375rem)] font-bold leading-[1.15] tracking-[-0.035em] text-[#292725] [text-wrap:balance]">
            Học tiếng Nhật mỗi ngày
          </h1>
          <p className="mt-3.5 max-w-[44ch] text-[15px] leading-[1.65] text-[#6d6762]">
            Luyện tập từ N5 đến N1, thi cùng bạn bè và theo dõi tiến bộ cùng
            NihonQuiz.
          </p>

          <div className="welcome-actions mt-6 flex flex-wrap items-center gap-3">
            <Button
              className="h-11 min-w-[152px] flex-1 px-6 text-sm font-semibold sm:flex-none"
              onClick={() => navigate("/login")}
            >
              Đăng nhập
            </Button>
            <Button
              variant="outline"
              className="h-11 min-w-[168px] flex-1 px-5 text-sm font-semibold sm:flex-none"
              onClick={() => navigate("/register")}
            >
              Đăng ký tài khoản
            </Button>
          </div>

          <ul className="welcome-highlights mt-7 space-y-2.5 border-t border-[#e8e3dc] pt-5">
            {highlights.map(({ icon: FeatureIcon, text }) => (
              <li
                key={text}
                className="flex items-center gap-2.5 text-[13.5px] leading-5 text-[#5b5652]"
              >
                <span className="grid size-6 shrink-0 place-items-center rounded-md bg-[#f2e6e4] text-[#a53a3d]">
                  <FeatureIcon className="size-3.5" strokeWidth={2} />
                </span>
                <span className="min-w-0">{text}</span>
              </li>
            ))}
          </ul>
        </section>

          <DemoQuestion />
        </div>
      </div>
    </div>
  );
}
