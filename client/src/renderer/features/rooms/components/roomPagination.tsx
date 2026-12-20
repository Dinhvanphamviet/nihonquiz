import { ChevronLeft, ChevronRight } from 'lucide-react'
import { Pagination, PaginationContent, PaginationItem } from '@/components/ui/pagination'
import { Button } from '@/components/ui/button'

export function RoomPagination({ offset, limit, hasMore, disabled, onPage, label = 'Phân trang phòng' }: {
  offset: number; limit: number; hasMore: boolean; disabled: boolean; onPage: (offset: number) => void; label?: string
}) {
  const page = Math.floor(offset / limit)
  return <Pagination aria-label={label} className="mt-6 w-auto">
    <PaginationContent>
      <PaginationItem><Button size="sm" variant="ghost" disabled={disabled || offset === 0} onClick={() => onPage(Math.max(0, offset - limit))}><ChevronLeft />Trước</Button></PaginationItem>
      {page > 1 && <PaginationItem><Button size="icon" variant="ghost" disabled={disabled} onClick={() => onPage(0)}>1</Button></PaginationItem>}
      {page > 2 && <PaginationItem><span aria-hidden className="px-2">…</span></PaginationItem>}
      {page > 0 && <PaginationItem><Button size="icon" variant="ghost" disabled={disabled} onClick={() => onPage(offset - limit)}>{page}</Button></PaginationItem>}
      <PaginationItem><Button aria-current="page" size="icon" className="pointer-events-none">{page + 1}</Button></PaginationItem>
      {hasMore && <PaginationItem><Button size="icon" variant="ghost" disabled={disabled} onClick={() => onPage(offset + limit)}>{page + 2}</Button></PaginationItem>}
      <PaginationItem><Button size="sm" variant="ghost" disabled={disabled || !hasMore} onClick={() => onPage(offset + limit)}>Tiếp<ChevronRight /></Button></PaginationItem>
    </PaginationContent>
  </Pagination>
}
