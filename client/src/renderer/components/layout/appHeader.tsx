import { Button } from "@/components/ui/button";
import { ChevronDown, GraduationCap, UserRound } from "lucide-react";
import { useState } from "react";
import type { User } from "@shared/models";
import { SignOutButton } from "@/features/auth/components/signOutButton";
import { Popover, PopoverContent, PopoverTrigger } from "@/components/ui/popover";

export interface AppHeaderProps {

  user: User;
  onOpenAccount: () => void;
}

export function AppHeader({ user, onOpenAccount }: AppHeaderProps) {
  const [open, setOpen] = useState(false);
  return (
    <header data-slot="app-header" className="flex h-16 shrink-0 items-center justify-end gap-6 border-b border-[#e2ded7] bg-[#fcfbf8] px-6 min-[1440px]:px-8 max-[1100px]:px-5">
      <Popover open={open} onOpenChange={setOpen}>
        <PopoverTrigger asChild>
          <Button variant="ghost" type="button" aria-label={`Tài khoản ${user.display_name}`}
            className="flex h-auto justify-start min-w-0 max-w-[min(420px,100%)] items-center gap-3 rounded-xl px-3 py-2 text-left transition-colors hover:bg-[#f2f0eb] data-[state=open]:bg-[#f2f0eb] focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35">
            <span aria-hidden="true" data-slot="student-avatar" className="grid size-10 shrink-0 place-items-center rounded-full border border-[#e5d4d0] bg-[#f0e4e2] text-[#a53a3d]">
              <GraduationCap className="size-6" strokeWidth={1.7} />
            </span>
            <span className="min-w-0 truncate text-sm font-semibold leading-5 text-[#292725]">{user.display_name}</span>
            <ChevronDown aria-hidden="true" className={`size-4 shrink-0 text-[#827d77] transition-transform ${open ? "rotate-180" : ""}`} />
          </Button>
        </PopoverTrigger>
        <PopoverContent align="end" sideOffset={10} className="w-[260px] rounded-2xl border-[#dedad3] bg-[#fcfbf8] p-1.5 shadow-lg">
          <div className="mx-2 mb-1 border-b border-[#e5e2dc] px-1 py-3">
            <p className="break-words text-sm font-semibold">{user.display_name}</p>
            <p className="mt-1 break-all text-xs text-[#77716c]">@{user.username}</p>
          </div>
          <Button variant="ghost" type="button" onClick={() => { setOpen(false); onOpenAccount(); }}
            className="flex h-10 justify-start w-full items-center gap-2.5 rounded-lg px-3 text-sm font-semibold text-[#57524e] hover:bg-[#f3f1ec] focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#a53a3d]/35">
            <UserRound className="size-4" />Thông tin tài khoản
          </Button>
          <SignOutButton />
        </PopoverContent>
      </Popover>
    </header>
  );
}
