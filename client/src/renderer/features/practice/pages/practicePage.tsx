import { useNavigate } from "react-router";

import { ExamConfigurationForm } from "@/features/practice/components/examConfigurationForm";
import { useExamGateway } from "@/features/exam/model/gateway";
import { PreviewNotice } from "@/features/exam/components/previewNotice";
import { PageHeader } from "@/components/layout/pageHeader";

export function PracticePage() {
  const navigate = useNavigate(), api = useExamGateway();
  return (
    <div data-slot="practice-page" className="min-w-0">
      <PageHeader title="Luyện tập" compact description="Chọn trình độ và nội dung bạn muốn ôn luyện." />
      <PreviewNotice />
      <ExamConfigurationForm purpose="practice" onSubmit={async config => {
        const created = await api.startPractice(config);
        navigate(`/app/practice/${created.id}/exam`, { replace: true });
      }} />
    </div>
  );
}
