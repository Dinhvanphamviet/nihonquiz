/**
 * @file reconnect-scheduler.ts
 * @brief Lập lịch kết nối lại với thời gian chờ tăng dần và độ lệch ngẫu nhiên.
 */
export class ReconnectScheduler {
  private timer?: ReturnType<typeof setTimeout>
  private attempt = 0

  /**
   * @brief Nhận nguồn ngẫu nhiên để tạo độ lệch khi kết nối lại.
   * @param random Hàm sinh số dùng cho jitter; có thể thay khi kiểm thử.
   */
  constructor(private readonly random: () => number = Math.random) {
    // Bước 1: Ghi nhận các tham số thành thuộc tính qua parameter properties; chưa thực hiện I/O.
  }

  /**
   * @brief Đặt một timer thử lại với backoff và jitter.
   * @param task Tác vụ bất đồng bộ cần xếp lịch hoặc thực thi tuần tự.
   */
  scheduleReconnect(task: () => Promise<void>): void {
    // Bước 1: Không tạo timer thứ hai khi đã có lịch chờ.
    if (this.timer !== undefined) return
    // Bước 2: Tăng khoảng chờ theo lũy thừa hai, chặn nền ở 15 giây và thêm tối đa 500 ms jitter.
    const delay = Math.min(1000 * 2 ** Math.min(this.attempt++, 4), 15000)
      + Math.floor(Math.max(0, Math.min(this.random(), 1)) * 500)
    // Bước 3: Đặt timer, xóa dấu lịch trước khi chạy task và cô lập lỗi Promise của task.
    this.timer = setTimeout(() => {
      this.timer = undefined
      // Tác vụ tự xử lý trạng thái kết nối. Chặn lỗi Promise thoát ra ngoài callback của timer.
      void task().catch(() => {})
    }, delay)
  }

  /**
   * @brief Hủy lịch thử lại và tùy chọn đặt lại số lần thất bại.
   * @param reset Có đặt lại bộ đếm thử kết nối khi hủy timer hay không.
   */
  cancelReconnect(reset = false): void {
    // Bước 1: Hủy timer và bỏ tham chiếu lịch chờ.
    clearTimeout(this.timer)
    this.timer = undefined
    // Bước 2: Đặt lại bộ đếm nếu bên gọi bắt đầu một chu kỳ kết nối mới.
    if (reset) this.attempt = 0
  }
}
