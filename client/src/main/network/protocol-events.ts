/**
 * @file protocol-events.ts
 * @brief Phân phối event giao thức đến các hàm theo dõi trong Main.
 */
import type { EventMessage, EventName, EventPayloads } from '../../shared/protocol'
import type { Unsubscribe } from '../../shared/ipc'

export type EventListener<E extends EventName> = (payload: EventPayloads[E]) => void | Promise<void>

export class ProtocolEvents {
  private readonly listeners = new Map<EventName, Set<(message: EventMessage) => void | Promise<void>>>()

  /**
   * @brief Đăng ký listener theo tên event của giao thức.
   * @param name Tên sự kiện giao thức được phép đăng ký.
   * @param listener Hàm nhận thông báo đã được giới hạn dữ liệu công khai.
   * @return Hàm hủy listener và xóa nhóm rỗng.
   */
  subscribeEvent<E extends EventName>(name: E, listener: EventListener<E>): Unsubscribe {
    /**
     * @brief Chuyển envelope event thành payload cho listener có kiểu cụ thể.
     * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
     * @return Giá trị void hoặc Promise do listener trả về.
     */
    // Bước 1: Bọc listener để chuyển envelope thành payload đúng kiểu của event.
    const wrapped = (message: EventMessage): void | Promise<void> => /* Bước 1: Chuyển envelope event thành payload cho listener có kiểu cụ thể. */ listener(message.payload as EventPayloads[E])
    // Bước 2: Lấy hoặc tạo tập listener theo tên rồi thêm wrapper.
    let group = this.listeners.get(name)
    if (!group) { group = new Set(); this.listeners.set(name, group) }
    group.add(wrapped)
    // Bước 3: Trả hàm gỡ wrapper, dọn nhóm nếu không còn listener.
    return () => {
      group.delete(wrapped)
      if (group.size === 0 && this.listeners.get(name) === group) this.listeners.delete(name)
    }
  }

  /**
   * @brief Phân phối một event đã được codec kiểm tra.
   * @param message Thông điệp hoặc nội dung lỗi cần xử lý theo kiểu tham số.
   */
  handleEvent(message: EventMessage): void {
    // Bước 1: Chụp tập listener của tên event và gọi từng hàm; cô lập cả lỗi đồng bộ lẫn Promise bị từ chối.
    for (const listener of [...(this.listeners.get(message.event) ?? [])]) {
      // Cô lập cả lỗi đồng bộ và Promise bị từ chối để các listener còn lại vẫn nhận được sự kiện.
      try { void Promise.resolve(listener(message)).catch(() => {}) } catch {}
    }
  }

  /**
   * @brief Xóa toàn bộ đăng ký sự kiện giao thức.
   */
  clear(): void {
    // Bước 1: Giải phóng tất cả nhóm listener khi transport được dọn.
    this.listeners.clear()
  }
}
