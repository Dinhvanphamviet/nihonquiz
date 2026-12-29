# Bàn giao backend câu đơn của Quân

Nhánh codex/quan-single-question-exam xuất phát main 81f5e8f, sau PR #57 của Việt.

## Luồng xử lý

1. Handler kiểm envelope, session và payload rồi gọi service đang có.
2. Service mở transaction. Bộ ghép đọc bank_ready_questions JOIN questions qua entry_id, kiểm chủ đề, cấp JLPT, dạng, section và độ khó của câu.
3. Bộ chọn dành câu cho mỗi section, bù quota 1–5 hoặc quota theo dạng. Quota cố định được xử lý trước quota bất kỳ. ID được dùng tối đa một lần.
4. Repository ghi mỗi câu vào exam_snapshots. Nội dung, ngữ liệu, đáp án, giải thích và khóa media được chép vào JSON. Khi bắt đầu phòng, service bốc lại bằng kho hiện hành và tạo phiên bản cho thành viên.
5. attempt_questions chọn phiên bản riêng hoặc bản gốc, tính position toàn bài. API câu, đáp án, media và chấm điểm dùng cùng lượt và cùng position.
6. Service kiểm quyền và thời gian trước khi đọc. Handler xuất các trường cho phép. Đáp án đúng và giải thích chỉ có ở review được cấp quyền.
7. Nộp/chốt bài, revision, event và rollback tiếp tục dùng transaction hiện có.

## API bàn giao Việt

GET_EXAM_SECTION nhận exam_id, section_position, after_position tùy chọn mặc định 0, limit tùy chọn mặc định 5 trong 1..100 và review tùy chọn.

Response gồm exam_id, section, items, next_after_position. Mỗi item có position toàn đề, jlpt_level, question_type, prompt, target_ref_id, options, instructions, stimuli, assets. Khi được xem lại có correct_option_position và explanation nếu có. Không có trường định vị nhóm. after_group_position bị từ chối.

Cả review=false và review=true cùng dùng contract trên, theo xác nhận của Quân. Việt cần cập nhật shared DTO, kiểm response Main và renderer tải đề/preview trước khi chạy Electron với backend mới. Frontend hiện tại vẫn dùng contract nhóm cho bài đang thi.

LIST_QUESTION_TYPES giữ hình thức response hiện có, selection_unit luôn là question. available_count và quota đều tính số câu.

## Điểm tích hợp phần Việt

- include/content.h, include/exam.h và common/models.c đổi DTO trang, quyền sở hữu và hàm free.
- protocol/validation.c nhận cursor mới và giới hạn 100 câu.
- question_bank/questions/bank_repository.c chỉ đổi tên bảng/cột tham chiếu snapshot.
- practice dùng lại API bộ ghép nên phần service START_PRACTICE tiếp tục giữ nguyên.
- attempt_history giữ cột và hành vi. Truy vấn tương quan được giới hạn đúng lượt trước khi nối đáp án để tránh quét snapshot không liên quan.
- bank.sql giữ nguyên.
- Fixture C và TLS dùng cùng schema câu đơn runtime, helper giả lập nhóm đã được gỡ.

## Dữ liệu và vận hành

init_db.py ghép bank.sql vào marker trong schema.sql và chỉ tạo DB mới. Không thay thế DB đang tồn tại. Các bản DB schema 8 từ trước refactor có cấu trúc snapshot cũ cần quy trình chuyển đổi riêng trước khi dùng backend này. Phần tự chuyển dữ liệu cũ nằm ngoài đợt này.

## Tệp thay đổi

- docs/protocol.md
- server/Makefile
- server/include/content.h
- server/include/exam.h
- server/include/exam_plan.h
- server/sql/README.md
- server/sql/demo.sql
- server/sql/generate_exam.py
- server/sql/init_db.py
- server/sql/schema.sql
- server/sql/test_catalog_readme.py
- server/sql/test_schema.py
- server/sql/test_seed_mock_media.py
- server/src/assets/asset_repository.c
- server/src/common/models.c
- server/src/exam/exam_groups.c
- server/src/exam/exam_handler.c
- server/src/exam/exam_service.c
- server/src/exam/exam_timer.c
- server/src/protocol/validation.c
- server/src/question_bank/questions/bank_repository.c
- server/src/questions/catalog_handler.c
- server/src/questions/exam_plan.c
- server/src/questions/exam_selection.c
- server/src/questions/question_repository.c
- server/tests/Makefile
- server/tests/answer_reader_test.c
- server/tests/auth_test.c
- server/tests/bank_admin_network_test.py
- server/tests/bank_catalog_test.c
- server/tests/bank_media_test.c
- server/tests/bank_questions_test.c
- server/tests/bank_sql_fixture.h
- server/tests/bank_status_test.c
- server/tests/bank_write_test.c
- server/tests/business_load_test.py
- server/tests/exam_plan_test.c
- server/tests/exam_runtime_test.c
- server/tests/history_network_test.py
- server/tests/history_test.c
- server/tests/interfaces_test.c
- server/tests/network_fixture.py
- server/tests/network_test.py
- server/tests/practice_network_test.py
- server/tests/practice_test.c
- server/tests/server_acceptance_test.py
- server/src/exam/exam_questions.c (thay exam_groups.c)


## Kiểm thử đã hoàn tất

- Build server C thành công, kiểm tra -Wall -Wextra -Werror -pedantic qua các target test.
- 13 bộ test C qua, gồm khôi phục 25.000 lựa chọn, phân trang, revision, frame, versioning, rollback, phân quyền, media và luyện tập.
- 31 test SQL qua.
- 8 test TLS kho, 5 test TLS luyện tập, 4 test TLS lịch sử, 25 test TLS mạng/phòng thi và 10 test TLS nghiệm thu server qua.
- ASan/UBSan và kiểm rò rỉ bộ nhớ cho exam_runtime_test qua.
- Hai test TLS từng skip đã bật và qua.
- Cập nhật test theo ràng buộc position=1 và quota câu đơn. Các kiểm tra dữ liệu hỏng mà schema trực tiếp cấm được kiểm ngay tại SQLite.
- Lệnh chạy từ WSL tại server gồm make, make -C tests test, các target test-bank-admin-network/test-practice-network/test-history-network/test-network/test-server-acceptance và python3 -B -m unittest discover trong sql.


## Quy ước tên hàm và chú thích của Quân

Các file C và header nội bộ của Quân trong questions, exam (trừ answer_reader của Việt), rooms, assets, net và logger có @file, @author Nguyễn Minh Quân, người phụ trách và tổng quan. Doxygen tại định nghĩa hàm ghi mục đích, tham số, kết quả, Luồng gọi và các bước xử lý. Những hàm đã có Bước 1, Bước 2 trong thân hàm tiếp tục dùng các bước đó. Luồng gọi liệt kê các đích gọi theo thứ tự xuất hiện, được thực thi theo nhánh và điều kiện trong code.

Hàm điều phối nghiệp vụ dùng service_*. Hàm truy vấn trong giao dịch của caller dùng repo_*_tx. Hàm thuần chọn câu, codec DTO, helper static, transport và logger giữ tên mô tả chức năng. Các hàm service_*_tx cần transaction từ caller, không tự commit. Chỉ cập nhật tên tại các chỗ gọi của practice, history và answer_reader để tích hợp.

| Tên trước | Tên sau |
| --- | --- |
| exam_find_tx | repo_exam_find_tx |
| attempt_find_tx | repo_attempt_find_tx |
| exam_sections_load_tx | repo_exam_sections_load_tx |
| exam_answer_target_tx | repo_exam_answer_target_tx |
| answer_upsert_tx | repo_answer_upsert_tx |
| answer_delete_tx | repo_answer_delete_tx |
| attempt_submit_tx | repo_attempt_submit_tx |
| attempt_result_load_tx | repo_attempt_result_load_tx |
| exam_close_tx | repo_exam_close_tx |
| exam_questions_page_tx | repo_exam_questions_page_tx |
| room_insert_tx | repo_room_insert_tx |
| room_find_by_code_tx | repo_room_find_by_code_tx |
| room_summary_load_tx | repo_room_summary_load_tx |
| room_list_tx | repo_room_list_tx |
| room_members_page_tx | repo_room_members_page_tx |
| room_member_insert_tx | repo_room_member_insert_tx |
| room_member_delete_tx | repo_room_member_delete_tx |
| room_results_page_tx | repo_room_results_page_tx |
| exam_begin_owned | service_exam_begin_owned |
| exam_finish | service_exam_finish |
| exam_finish_request | service_exam_finish_request |
| exam_get_state_tx | service_exam_get_state_tx |
| exam_require_active_section_tx | service_exam_require_active_section_tx |
| exam_require_review_tx | service_exam_require_review_tx |
| exam_get_state | service_exam_get_state |
| exam_get_section | service_exam_get_section |
| exam_update_answer | service_exam_update_answer |
| exam_clear_answer | service_exam_clear_answer |
| exam_submit | service_exam_submit |
| room_create | service_room_create |
| room_list | service_room_list |
| room_join | service_room_join |
| room_get | service_room_get |
| room_list_members | service_room_list_members |
| room_leave | service_room_leave |
| room_start | service_room_start |
| room_close | service_room_close |
| room_get_results | service_room_get_results |
| exam_start_tx | service_exam_start_tx |
| exam_finalize_due_tx | service_exam_finalize_due_tx |
| exam_finalize_overdue_tx | service_exam_finalize_overdue_tx |
| exam_timer_tick | service_exam_timer_tick |
| exam_close_with_events_tx | service_exam_close_with_events_tx |
| exam_emit_result_tx | service_exam_emit_result_tx |
| exam_config_validate_tx | service_exam_config_validate_tx |
| exam_plan_build_tx | service_exam_plan_build_tx |
| exam_room_versions_store_tx | service_exam_room_versions_store_tx |
| exam_sections_build_tx | service_exam_sections_build_tx |
| asset_find_authorized_tx | service_asset_find_authorized_tx |
| exam_get_asset | service_exam_get_asset |
| topic_list | service_topic_list |
| question_type_list_available | service_question_type_list_available |
| exam_plan_store_tx | repo_exam_plan_store_tx |
| question_candidates_load_tx | repo_question_candidates_load_tx |
| asset_find_for_section_tx | repo_asset_find_for_section_tx |


### Bổ sung quy ước trình bày trên PR #58

Đã kiểm tra đủ 25 tệp C/header nội bộ thuộc các module của Quân có @file, @author Nguyễn Minh Quân, người phụ trách và tổng quan. Các hàm có Doxygen ghi tham số, kết quả, luồng gọi thực tế và bước xử lý tại comment hoặc trong thân hàm. Các helper thuần vẫn dùng tên mô tả chức năng.

55 tên hàm public được chuẩn hóa theo service_*/repo_*_tx và cập nhật tại header, caller, wrapper kiểm thử và tài liệu. Phần practice, history và answer_reader của Việt chỉ cập nhật chỗ gọi theo tên mới. Payload TCP giữ contract đã bàn giao trước đó.
