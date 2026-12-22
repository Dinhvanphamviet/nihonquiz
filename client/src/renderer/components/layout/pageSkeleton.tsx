import { Skeleton } from '@/components/ui/skeleton'

type Layout = 'list' | 'form' | 'exam' | 'result' | 'review' | 'history' | 'room'
const panel = 'min-w-0 space-y-5 rounded-2xl border border-[#dfdbd4] bg-white p-5 sm:p-6'
function Lines() {
  return <div className="space-y-3"><Skeleton className="h-4 w-full" /><Skeleton className="h-4 w-5/6" /><Skeleton className="h-4 w-2/3" /></div>
}
function Question() {
  return <div className={panel}><Skeleton className="h-5 w-24" /><Lines /><div className="space-y-3">{[0, 1, 2, 3].map(index => <Skeleton key={index} className="h-14 w-full rounded-xl" />)}</div></div>
}

/** Khung tải theo bố cục; dữ liệu về là hiển thị ngay, không có thời gian chờ tối thiểu. */
export function PageSkeleton({ layout = 'list', header = true, label = 'Đang tải nội dung' }: { layout?: Layout; header?: boolean; label?: string }) {
  return <section role="status" aria-label={label} aria-busy="true" data-slot="page-skeleton" data-layout={layout} className="flex min-w-0 flex-1 flex-col gap-5">
    <span className="sr-only">{label}</span>
    <div aria-hidden="true" className="flex min-w-0 flex-1 flex-col gap-5">
      {header && <div className="flex min-h-20 items-center justify-between gap-4"><div className="w-1/2 space-y-3"><Skeleton className="h-8 w-56 max-w-full" /><Skeleton className="h-4 w-80 max-w-full" /></div><Skeleton className="h-10 w-28 shrink-0 rounded-xl" /></div>}
      {layout === 'exam' ? <div className="grid min-w-0 flex-1 grid-cols-[minmax(0,1fr)_200px] items-start gap-4 min-[1200px]:grid-cols-[minmax(0,1fr)_240px]">
        <Question /><div className={panel}><Skeleton className="h-12 w-full" /><Skeleton className="h-3 w-full" /><div className="grid grid-cols-4 gap-2">{Array.from({ length: 20 }, (_, index) => <Skeleton key={index} className="aspect-square w-full" />)}</div><Skeleton className="h-10 w-full" /></div>
      </div> : layout === 'form' ? <div className="grid items-start gap-5 min-[1200px]:grid-cols-[minmax(0,1fr)_300px]">
        <div className={panel}><Skeleton className="h-6 w-52" /><div className="grid gap-5 sm:grid-cols-3">{[0, 1, 2].map(index => <div key={index} className="space-y-3"><Skeleton className="h-4 w-24" /><Skeleton className="h-10 w-full" /></div>)}</div><Skeleton className="h-px w-full" /><Skeleton className="h-5 w-40" /><Skeleton className="h-10 w-72 max-w-full" /><Skeleton className="h-32 w-full rounded-xl" /></div>
        <div className={panel}><Skeleton className="h-5 w-40" /><Skeleton className="h-8 w-32" /><Lines /><Skeleton className="h-10 w-full" /></div>
      </div> : layout === 'result' || layout === 'room' ? <>
        <div className="grid items-stretch gap-5 min-[1200px]:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]"><div className={panel}><Skeleton className="h-6 w-56 max-w-full" /><Skeleton className="h-24 w-48 max-w-full" /><Skeleton className="h-2 w-full" /><div className="grid grid-cols-3 gap-3">{[0, 1, 2].map(index => <Skeleton key={index} className="h-28 w-full rounded-xl" />)}</div></div><div className={panel}><Skeleton className="h-6 w-40" />{[0, 1, 2, 3, 4].map(index => <Skeleton key={index} className="h-12 w-full" />)}</div></div>
        <Skeleton className="h-20 w-full rounded-2xl" />
      </> : layout === 'review' ? <><div className="flex flex-wrap gap-2">{Array.from({ length: 10 }, (_, index) => <Skeleton key={index} className="h-9 w-16" />)}</div><Question /></>
      : layout === 'history' ? <><div className="grid grid-cols-2 gap-4 xl:grid-cols-4">{[0, 1, 2, 3].map(index => <Skeleton key={index} className="h-28 w-full rounded-xl" />)}</div><div className={panel}><Lines /><Skeleton className="h-56 w-full" /></div><div className={panel}>{[0, 1, 2, 3].map(index => <Skeleton key={index} className="h-12 w-full" />)}</div></>
      : <><Skeleton className="h-16 w-full rounded-xl" /><div className="grid min-w-0 gap-4 xl:grid-cols-2">{Array.from({ length: 6 }, (_, index) => <div key={index} className={panel}><Skeleton className="h-5 w-40" /><Lines /><Skeleton className="ml-auto h-9 w-28" /></div>)}</div></>}
    </div>
  </section>
}

export function AppShellSkeleton() {
  return <div className="flex h-dvh min-w-0 overflow-hidden bg-[#f7f5f1]">
    <aside aria-hidden="true" className="hidden w-64 shrink-0 space-y-9 border-r bg-white p-6 md:block"><Skeleton className="mb-16 h-10 w-40" />{[0,1,2,3,4].map(index=><Skeleton key={index} className="h-10 w-full" />)}</aside>
    <div className="flex min-w-0 flex-1 flex-col"><div aria-hidden="true" className="flex h-20 shrink-0 items-center justify-end border-b bg-white px-8"><Skeleton className="h-10 w-32 rounded-full" /></div><main className="flex flex-1 flex-col overflow-auto p-6 sm:p-8"><PageSkeleton label="Đang khôi phục giao diện" /></main></div>
  </div>
}
