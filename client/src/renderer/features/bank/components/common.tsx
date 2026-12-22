import { ChevronLeft, ChevronRight } from 'lucide-react'
import { Button } from '@/components/ui/button'
import { PageSkeleton } from '@/components/layout/pageSkeleton'
import { Pagination, PaginationContent, PaginationItem } from '@/components/ui/pagination'
export const field = 'w-full rounded-lg border border-[#d9d5ce] bg-white px-3 py-2 text-sm outline-none focus:ring-2 focus:ring-[#a53a3d]/25'
export const panel = 'rounded-2xl border border-[#dfdbd4] bg-white p-5'
export function BankPager({ index, previous, next, loading, count }: { index: number; previous: () => void; next: (()=>void) | null; loading: boolean; count: number }) {
  return <div className="mt-5 flex flex-wrap items-center justify-between gap-4 text-sm text-muted-foreground"><span>{count} mục trên trang</span><Pagination className="mx-0 w-auto" aria-label="Phân trang ngân hàng"><PaginationContent>
    <PaginationItem><Button variant="ghost" size="sm" disabled={!index||loading} onClick={previous}><ChevronLeft/>Trước</Button></PaginationItem>
    <PaginationItem><Button size="icon" aria-current="page">{index+1}</Button></PaginationItem>
    <PaginationItem><Button variant="ghost" size="sm" disabled={!next||loading} onClick={()=>next?.()}>Tiếp<ChevronRight/></Button></PaginationItem>
  </PaginationContent></Pagination></div>
}
export function ReadStatus({ loading, error, retry }: { loading: boolean; error: string; retry:()=>void }) {
  return error ? <div role="alert" className="my-4 rounded-xl border p-4"><p>{error}</p><Button variant="outline" size="sm" className="mt-3" onClick={retry}>Thử lại</Button></div>
    : loading ? <div className="my-4"><PageSkeleton layout="form" header={false} label="Đang tải dữ liệu" /></div> : null
}
