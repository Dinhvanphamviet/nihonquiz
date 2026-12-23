import type { ReactNode } from "react";

interface PageHeaderProps {
  title: ReactNode;
  compact?: boolean;
  titleId?: string;
  description?: ReactNode;
  eyebrow?: ReactNode;
  badge?: ReactNode;
  actions?: ReactNode;
}

/** Các tiêu đề trang dùng chung căn lề và kiểu chữ. Từng trang cung cấp nội dung và nút thao tác. */
export function PageHeader({ title, titleId, description, eyebrow, badge, actions, compact = false }: PageHeaderProps) {
  return (
    <header data-slot="page-header" className={`flex flex-wrap justify-between gap-5 ${compact ? "items-center" : "items-start"}`}>
      <div className="min-w-0">
        {eyebrow && <p className="mb-2 text-sm font-semibold text-[#a53a3d]">{eyebrow}</p>}
        <div className="flex flex-wrap items-center gap-3">
          <h2 id={titleId} className={`${compact ? "text-2xl" : "text-[30px]"} font-bold leading-tight tracking-[-0.04em] text-[#292725]`}>{title}</h2>
          {badge}
        </div>
        {description && <p className="mt-3 text-[15px] leading-6 text-[#746f69]">{description}</p>}
      </div>
      {actions && <div className="flex shrink-0 flex-wrap items-center gap-3">{actions}</div>}
    </header>
  );
}