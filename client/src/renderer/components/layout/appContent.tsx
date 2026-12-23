import type { ReactNode } from "react";

/** Mỗi trang /app dùng một vùng cuộn và một khung nội dung chiếm hết chiều ngang. */
export function AppContent({ children }: { children: ReactNode }) {
  return (
    <main className="min-h-0 min-w-0 flex-1 overflow-y-auto [scrollbar-gutter:stable] p-6 min-[1440px]:p-8 max-[1100px]:p-5">
      <div data-slot="app-content" className="flex min-h-full w-full min-w-0 flex-col">
        {children}
      </div>
    </main>
  );
}