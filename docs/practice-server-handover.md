# Bàn giao server luyện tập T11

Nhánh `feat/practice-server`, từ main sau PR #40. Phần này chỉ triển khai server và test/tài liệu, không nối UI/Main/Preload. Schema DB, danh sách action, request/response wire và các thuật toán của Quân giữ nguyên. UI vẫn chỉ tạo đề custom theo độ khó hoặc dạng; không khôi phục lựa chọn JLPT.

## Đã triển khai

- `server/src/practice/practice_repository.c`: `repo_insert_practice_exam_tx` và biến thể nội bộ `repo_start_practice_insert_exam_tx` gọi helper INSERT draft dùng chung với phòng, mode=practice, room_code=NULL. Trigger DB tự thêm đúng một attempt chủ sở hữu; không insert attempt riêng.
- `practice_service.c`: `service_start_practice` sở hữu một BEGIN IMMEDIATE/COMMIT; xác minh phiên hiện hành trong DB/registry, chuẩn hóa cấu hình, ghép/lưu snapshot, bắt đầu và đọc trạng thái bằng helper có sẵn. Kiểm payload/frame trước commit; lỗi bất kỳ rollback, dọn toàn bộ kết quả/tài nguyên tạm.
- `practice_handler.c`: `handle_start_practice` dùng validator T03, parser chung, service và serializer ExamState hiện có. Router đã đăng ký ACTION_START_PRACTICE; các Makefile đã thêm nguồn.

Luồng thực hiện:

```text
START_PRACTICE { config }
  → protocol_validate_request_payload + exam_config_parse
  → BEGIN IMMEDIATE + require_authenticated_tx
  → service_exam_config_validate_tx
  → service_exam_plan_build_tx
  → repo_start_practice_insert_exam_tx(now) → repo_insert_exam_draft_tx
  → repo_exam_plan_store_tx
  → service_exam_start_tx
  → service_exam_get_state_tx
  → exam_started_response_fits("START_PRACTICE")
  → service_exam_finish: COMMIT hoặc ROLLBACK
  → exam_respond { exam: ExamState }
```

Practice không có phòng chờ: thành công trả mode=practice/status=running cùng exam_id, question_count, sections, attempt và deadline chính thức. Không phát EXAM_STARTED/ROOM_UPDATED/ROOM_LIST_UPDATED cho toàn phòng khi tạo practice; lõi service_exam_start_tx của Quân đã phân biệt mode này. Không lấy user_id từ payload; danh tính luôn lấy từ session đã xác minh.

## Những phần của Quân được dùng lại

| Nghiệp vụ | Helper/module sử dụng |
| --- | --- |
| Chuẩn hóa config và kiểm tra catalog | service_exam_config_validate_tx trong questions |
| Ghép quota, giữ trọn nhóm và dựng phần/snapshot | service_exam_plan_build_tx, repo_exam_plan_store_tx trong exam_plan |
| Bắt đầu, deadline và kiểm snapshot | service_exam_start_tx |
| Trạng thái công khai và attempt riêng | service_exam_get_state_tx, exam_state_json |
| Đọc phần/câu hỏi | GET_EXAM_SECTION / service_exam_get_section, không có bản practice riêng |
| Tải ảnh/audio theo quyền | GET_ASSET / service_exam_get_asset, không dùng API admin bank |
| Ghi/xóa đáp án, revision | UPDATE_ANSWER/CLEAR_ANSWER và service_exam_update_answer/service_exam_clear_answer |
| Nộp, chấm, đóng practice | SUBMIT_EXAM / service_exam_submit và các helper hiện có |
| Hết giờ, event kết quả | service_exam_timer_tick / service_exam_finalize_due_tx và event audience hiện có |
| Lịch sử | GET_HISTORY/LIST_MY_EXAMS hiện có |
| Kết thúc transaction và dọn event | service_exam_finish |

Không có SQL tính điểm, clone thuật toán selector, timer practice riêng hoặc route riêng cho đáp án practice.

## Refactor tối thiểu trong module phòng

`server/src/exam/exam_creation.c` chứa helper trích từ phần phòng của Quân:

- `exam_config_parse`: parser config trước nằm static trong room_handler.c; cả CREATE_ROOM và START_PRACTICE gọi cùng một bản.
- `repo_insert_exam_draft_tx`: SQL INSERT exams và exam_type_quotas trước nằm trong room_repository.c. Thêm tham số mode/room_code, repo_room_insert_tx giữ nguyên chữ ký và gọi helper này với MODE_ROOM; practice gọi với MODE_PRACTICE. Không có hai bản INSERT quota song song. Practice truyền created_at=now cùng mốc server của request để ghép lâu qua ranh giới giây vẫn có created_at≤started_at; phòng giữ mặc định created_at từ DB. Public repo_insert_practice_exam_tx ban đầu vẫn giữ chữ ký, chỉ biến thể nội bộ nhận now.
- `exam_response_fits` / `exam_started_response_fits`: trích phép kiểm frame trước commit của phòng; dùng cùng exam_state_json nhưng action riêng để tính đúng kích thước envelope.

Không sửa code ghép đề/chấm điểm/timer của Quân. Regression phòng, lõi làm bài và history phải tiếp tục đạt sau refactor này.

## Wire và ví dụ gọi

Action START_PRACTICE đã tồn tại trong protocol, nay có implementation thật. Payload không thêm field mới:

```json
{
  "config": {
    "exam_format": "custom",
    "selection_mode": "total",
    "jlpt_level": "N5",
    "topic_id": null,
    "duration_seconds": 1800,
    "difficulty_quotas": {"1": 10, "2": 0, "3": 0, "4": 0, "5": 0}
  }
}
```

Với by_type, dùng exam_format=custom, selection_mode=by_type, cấp N1–N5 và type_quotas theo contract. Số lượng là đơn vị catalog của từng dạng, không tự tách nhóm. Quota wildcard và mức cụ thể được giải bằng bộ ghép hiện có. Lỗi thiếu kho: INSUFFICIENT_QUESTIONS; config/phiên/quyền/DB/frame dùng lỗi đã có. Không thêm schema hoặc nới validator wire. Backend tiếp tục dùng khả năng chuẩn hóa config chung; UI không cung cấp tạo JLPT.

Response thành công vẫn `{ "exam": ExamState }`, envelope chứa server_time. Sau thành công gọi GET_EXAM/GET_EXAM_ANSWERS/GET_EXAM_SECTION/GET_ASSET/UPDATE_ANSWER/CLEAR_ANSWER/SUBMIT_EXAM giống thi phòng, dùng exam_id vừa nhận.

Tạo practice là thao tác ghi tạo mới: nếu mất kết nối sau commit hoặc dựng/encode response sau commit lỗi, bài có thể đã tồn tại. Không tự gửi START_PRACTICE lần nữa để retry mù. Client phải dùng cơ chế request không xác định kết quả cùng LIST_MY_EXAMS/GET_EXAM để xác minh; protocol chưa có khóa idempotency tạo practice.

## Phần client người nhận còn phải nối

Server đã sẵn sàng, nhưng `startPractice` và các API player/kết quả vẫn ở PlannedDesktopAPI, chưa expose qua Main/IPC/Preload. Tiếp tục checklist tại [exam-ui-handover.md](exam-ui-handover.md), từ mục Main → IPC → Preload, liveAdapter và điều hướng/recovery. Không đánh dấu toàn T11/T14/T15.2 UI end-to-end xong chỉ vì server/TLS đã đạt.

## Kiểm tra

Chạy bằng Linux/WSL tại root repository, chỉ dùng DB/tệp fixture tạm:

```bash
make -C server -j2 all test
make -C server test-practice-network
make -C server sanitize-practice
make -C server test-network test-history-network test-bank-admin-network
```

- practice_test.c: 8 nhóm gồm transaction caller, owner attempt duy nhất, tổng/theo dạng, gọi helper thực, giữ nhóm/snapshot, quyền/phiên, rollback từng giai đoạn cho total và by_type, lỗi commit/frame, wire extension, mốc thời gian tạo/bắt đầu nhất quán khi ghép qua ranh giới giây và timeout dùng lõi cũ. Linker wrap chỉ nằm trong test, không thêm hook production.
- practice_network_test.py: 5 ca TLS thật qua parser/router/server/DB; total→đáp án/revision→clear→submit→history, riêng tư/event audience, nhóm/snapshot, thiếu kho/input/auth/DB busy không để bài dở, ảnh GET_ASSET theo quyền và reconnect/timeout.
- Các test cũ của phòng/ghép đề/lõi thi/answer-reader/history/admin bank giữ nguyên; cần chạy lại để bảo vệ refactor helper dùng chung.

### Kết quả đã chạy trên bản cuối

- `make -C server -j2 all test test-network test-history-network test-bank-admin-network test-practice-network`: đạt. Toàn bộ suite C, gồm 8 nhóm practice mới, và 37 ca TLS (22 network/phòng/lõi thi, 4 history, 6 admin bank, 5 practice).
- `make -C server -j2 test-practice sanitize-practice`: đạt; ASan/UBSan/detect_leaks không báo lỗi.
- Regression xác định đã mô phỏng đồng hồ SQLite sang giây mới trong lúc tạo bài và xác nhận created_at=started_at=now của request, không có thời điểm tạo lớn hơn thời điểm bắt đầu.
- `git diff --check`: sạch; không thay đổi client/Main/Preload, schema/wire, nguồn selector/chấm điểm/timer/assets của Quân hoặc DB/media runtime.

Chưa commit/push. Log kiểm tra tại client/out/practice-server-final.log và practice-final-unit-sanitize.log, được Git ignore.
