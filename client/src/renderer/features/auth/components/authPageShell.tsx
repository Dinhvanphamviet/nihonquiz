import { ArrowLeft } from "lucide-react";
import type { ReactNode } from "react";

import { JapaneseLearningIllustration } from "@/assets/JapaneseLearningIllustration";
import { Button } from "@/components/ui/button";
import { Tabs, TabsList, TabsTrigger, TabsContent } from "@/components/ui/tabs";
import "./auth-page.css";

export type AuthTab = "login" | "register";

export interface AuthPageShellProps {
  title: string;
  description: string;
  activeTab: AuthTab;
  onBack: () => void;
  onSelectTab: (tab: AuthTab) => void;
  children: ReactNode;
}

export function AuthPageShell({
  title,
  description,
  activeTab,
  onBack,
  onSelectTab,
  children,
}: AuthPageShellProps) {
  return (
    <div data-auth-tab={activeTab} data-slot="auth-page" className="grid min-h-full min-w-0 grid-cols-1 min-[900px]:grid-cols-2">
      <section data-slot="auth-intro" className="hidden min-w-0 items-center justify-center bg-[#f4ece7] min-[900px]:flex px-12 py-8 max-[1180px]:px-8">
        <div className="w-full max-w-[480px]">
          <h1 data-slot="auth-intro-title" className="text-[46px] font-bold leading-[1.12] tracking-[-0.05em] text-[#2e2b29] max-[1180px]:text-[40px]">
            Luyện mỗi ngày.
            <span className="block text-[#a53a3d]">Vững tiếng Nhật.</span>
          </h1>
          <p data-slot="auth-intro-description" className="mt-5 max-w-[450px] text-[15px] leading-7 text-[#6f6863]">
            Luyện tập từ N5 đến N1, tham gia phòng thi và theo dõi tiến bộ cùng NihonQuiz.
          </p>
          <div data-slot="auth-illustration" className="mt-7 max-w-[470px] max-[1180px]:mt-5 max-[1180px]:max-w-[400px]">
            <JapaneseLearningIllustration />
          </div>
        </div>
      </section>

      <section data-slot="auth-form-region" className="flex min-w-0 flex-col bg-[#faf9f6] px-8 py-8 max-[1180px]:px-6 [@media(max-height:720px)]:py-6">
        <div data-slot="auth-card" className="mx-auto my-auto h-fit w-full min-w-0 max-w-[464px] rounded-2xl border border-[#dfdbd4] bg-white p-8 shadow-[0_6px_20px_rgba(52,46,41,0.05)]">
          <Button
            variant="ghost"
            type="button"
            data-slot="auth-back"
            onClick={onBack}
            className="-ml-1 h-auto w-fit justify-start hover:bg-transparent flex items-center gap-1.5 rounded-md px-1 py-1 text-xs font-semibold text-[#746f69] transition-colors hover:text-[#96383b] focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35"
          >
            <ArrowLeft className="size-3.5" />
            Trang chào
          </Button>

          <p data-slot="auth-eyebrow" className="mt-6 text-[11px] font-bold uppercase tracking-[0.14em] text-[#a53a3d]">
            Tài khoản
          </p>
          <h2 data-slot="auth-title" className="mt-2 text-[28px] font-bold leading-tight tracking-[-0.035em]">{title}</h2>
          <p data-slot="auth-description" className="mt-2 text-sm leading-6 text-[#77716c]">{description}</p>

          <Tabs value={activeTab} activationMode="manual" onValueChange={value => onSelectTab(value as AuthTab)} className="gap-0">
            <TabsList data-slot="auth-tabs" aria-label="Chọn biểu mẫu tài khoản" className="mt-6 grid h-auto group-data-[orientation=horizontal]/tabs:h-auto w-full grid-cols-2 rounded-lg bg-[#efefec] p-1">
              <TabsTrigger value="login" className="h-10 text-sm font-semibold data-[state=active]:bg-white data-[state=active]:text-[#302d2b]">Đăng nhập</TabsTrigger>
              <TabsTrigger value="register" className="h-10 text-sm font-semibold data-[state=active]:bg-white data-[state=active]:text-[#302d2b]">Đăng ký</TabsTrigger>
            </TabsList>
            <TabsContent value={activeTab} data-slot="auth-form-body" className="mt-6">{children}</TabsContent>
          </Tabs>
        </div>
      </section>
    </div>
  );
}
