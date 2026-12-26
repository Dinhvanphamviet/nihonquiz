/**
 * @file exam-controller.ts
 * @brief Điều phối luyện tập, làm bài, đọc kết quả và tải media.
 */
import type { EXAM_METHODS } from '../../shared/channels'
import type { IpcResult } from '../../shared/ipc'
import type { RequestPayloads, ResponsePayloads } from '../../shared/protocol'
import { roomExamMessages, type RoomExamRequests } from '../rooms/room-exam-requests'
import { AssetDownloader } from './asset-downloader'

export type ExamAction = typeof EXAM_METHODS[keyof typeof EXAM_METHODS]

export class ExamController {
  readonly assets: AssetDownloader

  constructor(private readonly requests: RoomExamRequests) {
    this.assets = new AssetDownloader(requests)
  }

  /**
   * @brief Gửi yêu cầu làm bài, xem lại và đọc kết quả qua RoomExamRequests.
   *
   * @par Luồng Client → Server — getExamAnswers() → sendExamRequest() → GET_EXAM_ANSWERS → handle_get_exam_answers() → service_get_exam_answers() → repo_get_exam_answers_tx()
   * @par Luồng Client → Server — getExamSection() → sendExamRequest() → GET_EXAM_SECTION → handle_get_exam_section() → exam_get_section() → exam_groups_page_tx()
   * @par Luồng Client → Server — updateAnswer() → sendExamRequest() → UPDATE_ANSWER → handle_update_answer() → exam_update_answer() → save_answer() → answer_upsert_tx()
   * @par Luồng Client → Server — clearAnswer() → sendExamRequest() → CLEAR_ANSWER → handle_clear_answer() → exam_clear_answer() → save_answer() → answer_delete_tx()
   * @par Luồng Client → Server — submitExam() → sendExamRequest() → SUBMIT_EXAM → handle_submit_exam() → exam_submit() → attempt_submit_tx() → attempt_result_load_tx()
   * @par Luồng Client → Server — getRoomResults() → sendExamRequest() → GET_ROOM_RESULTS → handle_get_room_results() → room_get_results() → room_results_page_tx()
   *
   * Hai thao tác sửa và xóa đáp án dùng chung save_answer(). Xem sendTimedExamRequest() cho các lệnh cần
   * giờ server.
   */
  sendExamRequest<A extends ExamAction>(action: A, payload: RequestPayloads[A]): Promise<IpcResult<ResponsePayloads[A]>> {
    return this.requests.send(action, payload)
  }

  /**
   * @brief Gọi API trạng thái/bắt đầu luyện tập và bổ sung mốc giờ server.
   *
   * @par Luồng Client → Server — startPractice() → sendTimedExamRequest() → START_PRACTICE → handle_start_practice() → service_start_practice() → repo_start_practice_insert_exam_tx() → repo_insert_exam_draft_tx()
   * @par Luồng Client → Server — getExam() → sendTimedExamRequest() → GET_EXAM → handle_get_exam() → exam_get_state() → exam_get_state_tx() → exam_find_tx() → attempt_find_tx()
   *
   * Main gọi sendExamRequest() rồi bổ sung server_time. Sau khi tạo lượt luyện tập, service lưu đề bằng
   * exam_plan_store_tx() và bắt đầu bằng exam_start_tx().
   *
   * @param action Tên thao tác được phép gửi theo giao thức.
   * @param payload Payload tương ứng với action hoặc event.
   * @return Kết quả IPC cùng server_time hoặc lỗi nếu không còn mốc kết nối.
   */
  async sendTimedExamRequest<A extends 'GET_EXAM' | 'START_PRACTICE'>(action: A, payload: RequestPayloads[A]):
    Promise<IpcResult<ResponsePayloads[A] & { server_time: number }>> {
    // Bước 1: Gọi API qua luồng kiểm tra dùng chung và giữ nguyên lỗi nếu có.
    const result = await this.sendExamRequest(action, payload)
    if (!result.ok) return result
    // Bước 2: Lấy giờ server ước lượng của transport hiện tại, từ chối nếu đã ngắt.
    const server_time = this.requests.network.serverTime
    // Mất mốc giờ của kết nối thì không lấy giờ máy thay thế vì có thể làm sai thời gian còn lại.
    if (server_time === null) return { ok: false, error: { code: 'CONNECTION_CLOSED',
      message: roomExamMessages.CONNECTION_CLOSED, details: {} } }
    // Bước 3: Ghép server_time vào payload để UI tính đồng hồ bài thi.
    return { ok: true, data: { ...result.data, server_time } }
  }
}
