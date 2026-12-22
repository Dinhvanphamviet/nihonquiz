import { Component, type ErrorInfo, type ReactNode } from 'react'

export class RenderErrorBoundary extends Component<{ children: ReactNode }, { failed: boolean }> {
  state = { failed: false }

  static getDerivedStateFromError() { return { failed: true } }

  componentDidCatch(_error: Error, info: ErrorInfo) {
    console.error('Không thể hiển thị giao diện NihonQuiz.', info.componentStack)
  }

  render() {
    if (!this.state.failed) return this.props.children
    return <main role="alert" className="flex min-h-dvh items-center justify-center bg-[#f7f5f1] p-6 text-[#292725]">
      <section className="w-full max-w-lg rounded-2xl border bg-white p-8 shadow-sm">
        <h1 className="text-xl font-bold">Chưa thể hiển thị màn hình</h1>
        <p className="mt-3 text-sm leading-6">Giao diện có thể vừa được cập nhật hoặc gặp lỗi. Hãy tải lại để mở lại trang hiện tại.</p>
        <p className="mt-2 text-sm leading-6">Đáp án đã lưu vẫn nằm trên máy chủ. Lựa chọn chưa bấm lưu có thể cần chọn lại.</p>
        <button type="button" className="mt-5 rounded-lg bg-[#a53a3d] px-4 py-2 font-semibold text-white"
          onClick={() => window.location.reload()}>Tải lại giao diện</button>
      </section>
    </main>
  }
}
