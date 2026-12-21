import { Clock3, ListChecks, UsersRound } from "lucide-react";
import type { ReactNode } from "react";

import type { RoomSummary } from "@shared/models";
import { RoomStatusBadge } from "./roomStatusBadge";

function formatDuration(seconds: number) {
  return `${Math.round(seconds / 60)} phút`;
}

export interface RoomCardProps {
  room: RoomSummary;
  action: ReactNode;
}

export function RoomCard({ room, action }: RoomCardProps) {
  return (
    <article data-slot="room-card" className="flex h-full min-h-[252px] min-w-0 flex-col rounded-xl border border-[#dfdbd4] bg-white p-5 transition-colors hover:border-[#c2bbb4] hover:bg-[#fffefa]">
      <div className="flex min-w-0 items-center justify-between gap-3">
          <span title={room.room_code} className="min-w-0 truncate font-mono text-lg font-bold tracking-[0.02em] text-[#302d2b]">
            {room.room_code}
          </span>
        <RoomStatusBadge status={room.status} />
      </div>
      <div className="mt-2 flex flex-wrap items-center gap-2">
          <span className="rounded-md bg-[#f3f0eb] px-2 py-1 text-[10px] font-bold text-[#68635e]">
            {room.exam_format === "jlpt" ? "Đề JLPT" : "Tùy chỉnh"}
          </span>
          {room.jlpt_level && (
            <span className="rounded-md bg-[#f0e4e2] px-2 py-1 text-[10px] font-bold text-[#96383b]">
              {room.jlpt_level}
            </span>
          )}
      </div>

      <p className="mt-3 flex min-w-0 items-center gap-1 text-sm text-[#746f69]">
        <span className="shrink-0">Chủ phòng:</span>
        <span className="truncate font-semibold text-[#45413e]" title={room.owner_name}>
          {room.owner_name}
        </span>
      </p>

      <div data-slot="room-card-metadata" className="mt-4 flex min-h-16 flex-wrap content-start gap-x-4 gap-y-2 rounded-lg bg-[#f8f6f2] px-3 py-3 text-xs text-[#6f6964]">
        <span className="flex items-center gap-1.5 whitespace-nowrap">
          <UsersRound className="size-3.5 text-[#96383b]" />
          {room.member_count} thành viên
        </span>
        <span className="flex items-center gap-1.5 whitespace-nowrap">
          <ListChecks className="size-3.5 text-[#96383b]" />
          {room.question_count === null ? (
            <span title="Số câu được xác định khi bắt đầu">Chưa xác định</span>
          ) : (
            `${room.question_count} câu`
          )}
        </span>
        <span className="flex items-center gap-1.5 whitespace-nowrap">
          <Clock3 className="size-3.5 text-[#96383b]" />
          {formatDuration(room.duration_seconds)}
        </span>
      </div>

      <div data-slot="room-card-action" className="mt-auto flex min-h-9 min-w-0 justify-end pt-5 [&_button]:shrink-0">{action}</div>
    </article>
  );
}
