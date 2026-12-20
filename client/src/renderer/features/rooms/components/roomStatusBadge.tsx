import type { ExamStatus as RoomStatus } from "@shared/models";

const statusStyles: Record<RoomStatus, { label: string; className: string; dot: string }> = {
  waiting: {
    label: "Đang chờ",
    className: "bg-[#edf4e9] text-[#526b49]",
    dot: "bg-[#6f8b63]",
  },
  running: {
    label: "Đang thi",
    className: "bg-[#faf3df] text-[#806221]",
    dot: "bg-[#b88734]",
  },
  finished: {
    label: "Đã kết thúc",
    className: "bg-[#f0efed] text-[#68635e]",
    dot: "bg-[#99938d]",
  },
};

export interface RoomStatusBadgeProps {
  status: RoomStatus;
}

export function RoomStatusBadge({ status }: RoomStatusBadgeProps) {
  const style = statusStyles[status];

  return (
    <span
      className={`inline-flex shrink-0 items-center whitespace-nowrap gap-1.5 rounded-full px-2.5 py-1 text-[10px] font-bold ${style.className}`}
    >
      <span className={`size-1.5 rounded-full ${style.dot}`} />
      {style.label}
    </span>
  );
}
