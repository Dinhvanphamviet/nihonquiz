import { Link } from 'react-router'
import { PageHeader } from '@/components/layout/pageHeader'

export function FeaturePendingPage({ title }: { title: string }) {
  return <section><PageHeader title={title} description="Chức năng đang được hoàn thiện." />
    <Link to="/app" className="mt-6 inline-block text-sm font-semibold text-primary underline">Về trang chủ</Link>
  </section>
}
