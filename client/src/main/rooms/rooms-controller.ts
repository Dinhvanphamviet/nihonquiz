/**
 * @file rooms-controller.ts
 * @brief Danh mục, quản lý phòng và thông báo khi thi.
 */
import type { IpcResult } from '../../shared/ipc'
import type { EventPayloads, RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import type { ROOM_METHODS, ROOM_EVENTS, EXAM_EVENTS } from '../../shared/channels'
import type { RoomExamRequests } from './room-exam-requests'

export type RoomAction = typeof ROOM_METHODS[keyof typeof ROOM_METHODS]
type RoomEvent = typeof ROOM_EVENTS[keyof typeof ROOM_EVENTS] | typeof EXAM_EVENTS[keyof typeof EXAM_EVENTS]

export class RoomsController {
  constructor(private readonly requests: RoomExamRequests) {}

  /**
   * @brief Gửi yêu cầu danh mục và quản lý phòng qua RoomExamRequests.
   *
   * @par Luồng Client → Server — listTopics() → sendRoomRequest() → LIST_TOPICS → handle_list_topics() → topic_list()
   * @par Luồng Client → Server — listQuestionTypes() → sendRoomRequest() → LIST_QUESTION_TYPES → handle_list_question_types() → question_type_list_available()
   * @par Luồng Client → Server — createRoom() → sendRoomRequest() → CREATE_ROOM → handle_create_room() → room_create() → insert_room() → room_insert_tx() → repo_insert_exam_draft_tx()
   * @par Luồng Client → Server — listRooms() → sendRoomRequest() → LIST_ROOMS → handle_list_rooms() → room_list() → room_list_tx()
   * @par Luồng Client → Server — joinRoom() → sendRoomRequest() → JOIN_ROOM → handle_join_room() → room_join() → room_member_insert_tx()
   * @par Luồng Client → Server — getRoom() → sendRoomRequest() → GET_ROOM → handle_get_room() → room_get() → room_details_tx() → room_summary_load_tx()
   * @par Luồng Client → Server — listRoomMembers() → sendRoomRequest() → LIST_ROOM_MEMBERS → handle_list_room_members() → room_list_members() → room_members_page_tx()
   * @par Luồng Client → Server — leaveRoom() → sendRoomRequest() → LEAVE_ROOM → handle_leave_room() → room_leave() → room_member_delete_tx()
   * @par Luồng Client → Server — startRoom() → sendRoomRequest() → START_ROOM → handle_start_room() → room_start() → exam_plan_store_tx() → exam_room_versions_store_tx() → exam_start_tx()
   * @par Luồng Client → Server — closeRoom() → sendRoomRequest() → CLOSE_ROOM → handle_close_room() → room_close() → exam_close_with_events_tx() → exam_close_tx()
   *
   * Hai truy vấn danh mục đầu chạy trực tiếp trong question_repository.c.
   * Các lệnh phòng đi qua room_service.c. Khi bắt đầu thi, exam_start_tx() ghi thời điểm bắt đầu trong
   * exam_timer.c.
   */
  sendRoomRequest<A extends RoomAction>(action: A, payload: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    return this.requests.send(action, payload)
  }

  /**
   * @brief Chuyển event phòng/bài thi cho tính năng khi client còn đăng nhập.
   * @param name Tên sự kiện giao thức được phép đăng ký.
   * @param listener Hàm nhận thông báo đã được giới hạn dữ liệu công khai.
   * @return Hàm hủy đăng ký sự kiện.
   */
  onEvent<E extends RoomEvent>(name: E, listener: (payload: EventPayloads[E]) => void): () => void {
    // Bước 1: Đăng ký event và chỉ gọi listener khi transport connected, auth authenticated.
    return this.requests.network.subscribeEvent(name, payload => {
      if (this.requests.network.state === 'connected' && this.requests.auth.getAuthState().status === 'authenticated') listener(payload)
    })
  }
}
