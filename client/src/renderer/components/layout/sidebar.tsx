import { useAuth } from '@/features/auth/hooks/useAuth';
import {
  LibraryBig,
  BarChart3,
  BookOpenCheck,
  Home,
  Settings,
  UsersRound,
  type LucideIcon,
} from "lucide-react";
import { NavLink, useLocation } from "react-router";

import { Button } from "@/components/ui/button";
import { Tooltip, TooltipContent, TooltipProvider, TooltipTrigger } from "@/components/ui/tooltip";

const navItems: { label: string; path: string; icon: LucideIcon }[] = [
  { label: "Trang chủ", path: "/app", icon: Home },
  { label: "Luyện tập", path: "/app/practice", icon: BookOpenCheck },
  { label: "Phòng thi", path: "/app/rooms", icon: UsersRound },
  { label: "Lịch sử & thống kê", path: "/app/history", icon: BarChart3 },
];

export interface SidebarProps {
  onOpenConnection: () => void;
}

export function Sidebar({ onOpenConnection }: SidebarProps) {
  const { pathname } = useLocation();
  const { state } = useAuth();
  const items = state.user?.role === "admin" ? [...navItems, { label: "Quản lý kho", path: "/app/bank", icon: LibraryBig }] : navItems;
  return (
    <aside data-slot="app-sidebar" className="flex h-full w-[232px] shrink-0 flex-col border-r border-[#e2ded7] bg-[#fcfbf8] px-4 py-6 max-[1199px]:w-[76px] max-[1199px]:px-3 max-[1199px]:py-4">
      <div aria-label="NihonQuiz" className="mb-9 flex h-10 shrink-0 items-center gap-3 px-2 max-[1199px]:mb-6 max-[1199px]:justify-center max-[1199px]:px-0">
        <span aria-hidden="true" className="grid size-9 shrink-0 place-items-center rounded-lg bg-[#a53a3d] text-base font-bold text-white">日</span>
        <span aria-hidden="true" className="text-xl font-bold tracking-[-0.035em] text-[#292725] max-[1199px]:hidden">
          Nihon<span className="text-[#a53a3d]">Quiz</span>
        </span>
      </div>

      <TooltipProvider delayDuration={250}>
        <nav aria-label="Điều hướng chính" className="min-h-0 space-y-1.5 overflow-y-auto">
          {items.map((item) => {
            const NavIcon = item.icon;
            const isActive = pathname === item.path || (item.path !== "/app" && pathname.startsWith(`${item.path}/`));
            return (
              <Tooltip key={item.path}>
                <TooltipTrigger asChild>
                  <NavLink
                    to={item.path}
                    end={item.path === "/app"}
                    aria-label={item.label}
                    className={`flex h-11 items-center gap-3 rounded-lg px-3 text-sm font-semibold transition-colors max-[1199px]:justify-center max-[1199px]:px-0 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-inset focus-visible:ring-[#a53a3d]/35 ${
                        isActive
                          ? "bg-[#f0e4e2] text-[#91363a]"
                          : "text-[#68645f] hover:bg-[#f2f0eb] hover:text-[#2e2b29]"
                      }`}
                  >
                    <NavIcon aria-hidden="true" className="size-[18px] shrink-0" strokeWidth={1.8} />
                    <span className="max-[1199px]:hidden">{item.label}</span>
                  </NavLink>
                </TooltipTrigger>
                <TooltipContent side="right" sideOffset={12} className="min-[1200px]:hidden">{item.label}</TooltipContent>
              </Tooltip>
            );
          })}
        </nav>

        <div className="mt-auto shrink-0 pt-6">
          <Tooltip>
            <TooltipTrigger asChild>
              <Button
                type="button"
                variant="ghost"
                aria-label="Cài đặt"
                onClick={onOpenConnection}
                className="h-11 w-full justify-start gap-3 rounded-lg px-3 text-sm font-semibold text-[#68645f] hover:bg-[#f2f0eb] hover:text-[#2e2b29] max-[1199px]:justify-center max-[1199px]:px-0"
              >
                <Settings aria-hidden="true" className="size-[18px] shrink-0" strokeWidth={1.8} />
                <span className="max-[1199px]:hidden">Cài đặt</span>
              </Button>
            </TooltipTrigger>
            <TooltipContent side="right" sideOffset={12} className="min-[1200px]:hidden">Cài đặt</TooltipContent>
          </Tooltip>
        </div>
      </TooltipProvider>
    </aside>
  );
}
