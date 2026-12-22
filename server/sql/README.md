# Cài đặt database NihonQuiz

Server C dùng SQLite để lưu tài khoản, ngân hàng câu hỏi JLPT, phòng thi, lượt luyện tập, bài làm và kết quả. [Mô tả database](../../docs/database.md)

## Cài đặt và khởi động

Cần SQLite **3.38 trở lên** cho cả thư viện C và module `sqlite3` của Python. Build server còn dùng Jansson, OpenSSL và libsodium; [hướng dẫn T00](../../docs/development.md) mô tả đầy đủ. Trên Ubuntu hoặc WSL, cài các gói sau.

```sh
sudo apt update
sudo apt install build-essential pkg-config libsqlite3-dev sqlite3 python3 libjansson-dev libssl-dev libsodium-dev openssl ca-certificates git
sqlite3 --version
python3 -c "import sqlite3; print(sqlite3.sqlite_version)"
```

Chạy các lệnh sau từ thư mục gốc repo dưới tài khoản chạy server.

```sh
python3 server/sql/init_db.py
make -C server
make -C server run
```

Trình cài dùng [schema.sql](schema.sql) để tạo `server/data/nihonquiz.sqlite`. Script kiểm tra tính toàn vẹn và khóa ngoại trước khi ghi file đích, đồng thời từ chối ghi đè file đã có. Git bỏ qua dữ liệu chạy trong `server/data/`.

Server mở database ở chế độ đọc/ghi, bật khóa ngoại và kiểm tra schema. Khi thành công, chương trình in `NihonQuiz database ready: data/nihonquiz.sqlite` rồi thoát. Vòng lặp TCP sẽ dùng kết nối này khi phần mạng được tích hợp.

## Nâng cấp database đang dùng

Server trên nhánh đề ngẫu nhiên dùng schema **7**. Nếu server đang dùng schema 5 hoặc 6, dừng server rồi tạo một file mới từ thư mục gốc repo. Các file DB v6 được sao lưu nguyên trạng trước khi bổ sung cấu trúc đề riêng. File v6 gốc không bị sửa; phòng đã bắt đầu và bài làm cũ vẫn dùng snapshot ban đầu.

```sh
python3 server/sql/migrate_v1.py server/data/nihonquiz.sqlite server/data/nihonquiz-upgraded.sqlite
make -C server
./server/build/nihonquiz-server server/data/nihonquiz-upgraded.sqlite
```

Tài khoản và bài làm cũ lần lượt nhận role `user` và revision đáp án `0`. Đáp án, điểm và lịch sử được giữ lại. File nguồn được mở ở chế độ chỉ đọc. Sau khi kiểm tra file mới, dùng đường dẫn này khi chạy server và giữ file cũ làm bản sao lưu.

## Chạy thử với dữ liệu mẫu

Tạo một database riêng có tài khoản, câu hỏi, phòng thi và lượt luyện tập mẫu. Chạy các lệnh từ thư mục gốc repo.

```sh
python3 server/sql/init_db.py server/data/demo.sqlite --demo
./server/build/nihonquiz-server server/data/demo.sqlite
sqlite3 -readonly server/data/demo.sqlite 'PRAGMA integrity_check; PRAGMA foreign_key_check;'
```

`integrity_check` trả về `ok`. `foreign_key_check` trả về rỗng khi các khóa ngoại hợp lệ. Tài khoản mẫu dùng chuỗi đánh dấu và không đăng nhập được. Với hình và audio mẫu, đường dẫn `storage_key` được tính từ `server/sql/`.

Có thể dùng ngay [quiz_demo.sqlite](quiz_demo.sqlite) để xem dữ liệu. Mở file ở chế độ chỉ đọc để giữ nguyên dữ liệu trong repo.

```sh
sqlite3 -readonly server/sql/quiz_demo.sqlite
```

```sql
SELECT room_code, status, member_count FROM room_list ORDER BY room_code;
SELECT room_code, display_name, correct_count, question_count
FROM room_results ORDER BY room_code, correct_count DESC;
SELECT correct_count, question_count, submit_reason
FROM attempt_history WHERE mode = 'practice';
```

Phòng `JP-101` đã kết thúc với hai kết quả **3/3** và **1/3**. Hai phòng `JP-102` và `JP-103` đang chờ. Lượt luyện tập đã nộp có kết quả **1/2**. Gõ `.quit` để thoát SQLite CLI.

### Ghép và bắt đầu đề mẫu

Các lệnh sau thay đổi file `server/data/demo.sqlite` đã tạo ở trên.

```sh
python3 server/sql/generate_exam.py server/data/demo.sqlite 11 --start
python3 server/sql/generate_exam.py server/data/demo.sqlite 12 --start
```

Phòng `JP-102` số 11 ghép theo tổng số câu và in `Exam 11: 2 complete groups.`. Phòng `JP-103` số 12 ghép theo dạng bài và in `Exam 12: 3 complete groups.`. Phòng 12 có một câu ★ mức 3, một bài đọc ngắn mức 2 và một bài đọc ngắn mức 4. Hai bài đọc có lần lượt 2 và 3 câu, nên tổng số câu của đề là **6**. Bỏ `--start` nếu chỉ muốn ghép và giữ phòng ở trạng thái chờ.

Có thể thay cấu hình cho một phòng mẫu **đang chờ** bằng `--quota`. Ví dụ dưới đây thay các chỉ tiêu phòng 12 bằng hai bài đọc ngắn thuộc bất kỳ mức khó nào. Chạy trên một bản demo mới nếu đã bắt đầu phòng 12.

```sh
python3 server/sql/generate_exam.py server/data/demo.sqlite 12 --quota reading_short any 2
```

## Cấu trúc ngân hàng câu hỏi và đề thi

### Seed kho mock rộng vào DB đang dùng

`seed_mock_bank.py` thêm dữ liệu thử nghiệm vào **DB v6/v7 đã có**, không tạo lại schema, không sửa/xóa tài khoản, phiên, phòng, bài làm hoặc câu hỏi cũ. Chạy từ gốc repo trong WSL/Linux:

```bash
python3 -B server/sql/seed_mock_bank.py server/data/nihonquiz.sqlite --media-root server/data/media
```

Mặc định chỉ bổ sung cho mỗi dạng đến **50 câu**, tính cả câu đã có, câu tự nhập và câu đang tắt. Trên DB rỗng, kết quả là **21 dạng × 50 = 1.050 câu**. Nếu DB đã giảm còn 50 câu mỗi dạng, chạy lại không thêm câu, kể cả các nhãn mẫu cũ không còn liên tiếp. Dạng đã vượt 50 được giữ nguyên, không seed thêm và không tự xóa dữ liệu; câu tùy chỉnh không có mã dạng cũng được giữ nguyên. Đây là số câu, không phải số nhóm.

Script dùng đúng bốn chủ đề mẫu **Từ vựng, Ngữ pháp, Đọc hiểu, Nghe hiểu**; dạng nào thuộc category nào chỉ seed vào chủ đề đó. Các câu bổ sung ưu tiên phủ trình độ hợp lệ và năm mức khó trước khi tăng số câu trong từng ô. Với kho rỗng, phủ đủ 83 tổ hợp cấp–dạng × 5 độ khó. Nếu kho cũ lệch phân bố nhưng đã đủ 50 câu, script không thay đổi câu cũ để cân lại. Nhóm 1/2/3 câu được tạo nguyên vẹn, không cắt nhóm để đạt giới hạn. Có câu sắp xếp ★, ô trống, bài đọc A/B, bảng và nghe 3 hoặc 4 lựa chọn. Nội dung mang nhãn `NihonQuiz mock v1`; mẫu câu/media có lặp để kiểm thử chức năng, không phải bộ đề luyện thi chuẩn hóa. Không đổi schema/protocol.

**Chế độ kho lớn chỉ bật khi truyền rõ `--groups-per-cell`.** Ví dụ `--groups-per-cell 24` tạo kho kiểm thử cũ 9.960 nhóm/13.140 câu mock (cộng dữ liệu có sẵn); `--groups-per-cell 2` tạo 830 nhóm/1.095 câu mock. Chế độ này chủ động bỏ giới hạn mặc định 50 câu/dạng, dùng cho stress test; không dùng nếu muốn giữ kho runtime ở 50 câu/dạng. Chạy lại bỏ qua nhãn đã seed, không dùng REPLACE hoặc sửa câu cũ. Test TLS kho lớn truyền `--groups-per-cell 24` để giữ đúng quy mô kiểm thử.

Nếu đã dùng bản seed cũ có 12 chủ đề theo bối cảnh (Đời sống, Du lịch...), có thể chuẩn hoá **chỉ dữ liệu mock mang nhãn của script**:

```bash
python3 -B server/sql/seed_mock_bank.py server/data/nihonquiz.sqlite \
  --media-root server/data/media --normalize-legacy-topics
```

Chế độ này sao lưu SQLite nhất quán (gồm dữ liệu WAL) vào `server/data/backups/*-before-topics-*.sqlite` trước khi ghi, rồi chuẩn hoá trong một transaction: giữ ID nhóm/câu, nội dung/đáp án, cờ hoạt động và media; đổi topic_id của câu mock theo category, chuẩn hoá nhãn mẫu và bỏ các chủ đề mock cũ không còn dùng. Nếu bài thi đã bắt đầu tham chiếu ID chủ đề cũ, ID đó được giữ để đặt tên một chủ đề chuẩn; vì vậy tên chủ đề hiển thị của bài cũ có thể đổi như thao tác đổi tên chủ đề admin. Không đổi hàng exams, payload snapshot, attempts/answers/kết quả, tài khoản hoặc phiên.

Script từ chối và rollback nếu chủ đề cũ còn chứa câu không thuộc mock, có phòng/bài chờ chưa bắt đầu đang lọc chủ đề cũ, hoặc không thể giữ đủ các ID lịch sử trong bốn tên chuẩn. Chủ đề riêng không thuộc 12 tên mock cũ được giữ nguyên; script không phải công cụ xoá sạch ngân hàng. Chạy lại không tạo trùng. Sau khi chuẩn hoá, F5 client để tải lại danh sách chủ đề; không cần tạo lại DB hoặc media.

Ảnh PNG và audio WAV lấy từ `demo-assets/`, sao chép nguyên byte vào `server/data/media/mock-bank-v1/`; DB chỉ lưu metadata và tham chiếu phiên bản. Dùng chung 2 file media để kiểm tra tải ảnh/audio, không lưu file dưới dạng JSON/base64 trong DB. File và metadata được đối chiếu SHA-256/kích thước. Chạy server từ gốc repo với thư mục media tương ứng:

```bash
./server/build/nihonquiz-server --host 0.0.0.0 --port 8443 \
  --db server/data/nihonquiz.sqlite --media-root server/data/media \
  --tls-cert server/data/tls/server-cert.pem --tls-key server/data/tls/server-key.pem
```

Client cần mở lại trang Tạo phòng để đọc danh mục mới nếu trang đang mở trước lúc seed. Script ghi trong một transaction, xác minh tất cả nhóm mới có trong `bank_ready_groups` với lựa chọn JLPT hợp lệ, kiểm tra khóa ngoại và integrity rồi mới commit. Lỗi giữa chừng rollback dữ liệu; các file media dùng chung đã tạo có thể được giữ lại để chạy lại an toàn. DB và media runtime nằm trong `server/data/`, được Git bỏ qua; script và test có thể commit để thành viên khác tự seed.

Script cũng đồng bộ hai view `bank_ready_groups`, `bank_group_payloads` và trigger `exams_validate_start` từ schema chuẩn vào DB v6 đã có. Các truy vấn được tối ưu để lấy media theo nhóm và không quét lại toàn kho cho điều kiện JLPT sau khi snapshot đã được xác minh. Giữ nguyên cột view, payload, dữ liệu lịch sử và `user_version=6`; không tăng hạn chờ request 15 giây. Chạy lại script cập nhật SQL ngay cả khi toàn bộ nhóm mẫu đã tồn tại; kết quả báo riêng `refreshed_views` và `refreshed_triggers`.

Kiểm tra tự động trên DB tạm, không sửa DB thật:

```bash
python3 -B -m unittest discover -s server/sql -p 'test_seed_mock_bank.py' -v
```

Test kiểm tra chạy lại không trùng, giữ nguyên bảng dữ liệu cũ, đủ 83 tổ hợp ở 5 mức, readiness, nhóm 1/2/3 câu, media thật và rollback. Nghiệm thu thêm qua Electron/TLS thật từ `client/` sau khi build server và client:

```powershell
$env:NIHONQUIZ_TEST_WIDE_BANK = '1'
npm run test:rooms:electron
Remove-Item Env:NIHONQUIZ_TEST_WIDE_BANK
```

Chế độ này tự seed kho đầy đủ vào DB tạm, chạy luồng phòng/client, bắt đầu đề JLPT 50 câu ở N1–N5, đề custom theo chủ đề và đề theo nhóm; tải ảnh/audio qua GET_ASSET rồi kiểm tra byte/hash. Không tạo tài khoản hoặc bài thi thử trong DB người dùng.

Schema hỗ trợ **21 dạng câu** và **83 tổ hợp cấp độ–dạng bài** ở năm cấp JLPT. `jlpt_level_question_types` xác định dạng nào có ở mỗi cấp. `jlpt_test_sections` quy định thứ tự và thời lượng của các phần thi. [Cấu trúc JLPT](https://www.jlpt.jp/e/guideline/testsections.html)

| Nhóm | Dạng câu | Mã trong schema | Cấp độ |
| --- | --- | --- | --- |
| Từ vựng (goi) | Đọc kanji | `kanji_reading` | N5–N1 |
| Từ vựng | Chọn cách viết | `orthography` | N5–N2 |
| Từ vựng | Cấu tạo từ | `word_formation` | N2 |
| Từ vựng | Chọn từ theo ngữ cảnh | `contextual_expression` | N5–N1 |
| Từ vựng | Chọn cách diễn đạt tương đương | `paraphrase` | N5–N1 |
| Từ vựng | Chọn cách dùng từ | `usage` | N4–N1 |
| Ngữ pháp (bunpou) | Chọn mẫu ngữ pháp | `grammar_form` | N5–N1 |
| Ngữ pháp | Sắp xếp câu, chọn mảnh tại ★ | `sentence_composition` | N5–N1 |
| Ngữ pháp | Ngữ pháp trong văn bản | `text_grammar` | N5–N1 |
| Đọc hiểu | Đoạn ngắn | `reading_short` | N5–N1 |
| Đọc hiểu | Đoạn vừa | `reading_medium` | N5–N1 |
| Đọc hiểu | Đoạn dài | `reading_long` | N3, N1 |
| Đọc hiểu | Tổng hợp nhiều văn bản | `reading_integrated` | N2, N1 |
| Đọc hiểu | Hiểu chủ đề hoặc luận điểm | `reading_thematic` | N2, N1 |
| Đọc hiểu | Tra cứu thông tin | `reading_information` | N5–N1 |
| Nghe hiểu | Hiểu nhiệm vụ | `listening_task` | N5–N1 |
| Nghe hiểu | Nắm điểm chính | `listening_points` | N5–N1 |
| Nghe hiểu | Hiểu khái quát | `listening_outline` | N3–N1 |
| Nghe hiểu | Chọn lời nói theo tình huống | `listening_utterance` | N5–N3 |
| Nghe hiểu | Phản hồi nhanh | `listening_quick` | N5–N1 |
| Nghe hiểu | Hiểu tổng hợp | `listening_integrated` | N2, N1 |

Dạng đọc tổng hợp dùng các ngữ liệu A/B theo thứ tự. Dạng nghe tổng hợp có thể dùng một audio cho nhiều câu. Dạng phản hồi nhanh và chọn lời nói theo tình huống dùng ba lựa chọn phát bằng audio. Dạng chọn lời nói theo tình huống còn có hình minh họa. [Hướng dẫn và ví dụ chính thức](https://www.jlpt.jp/e/reference/pdf/guidebook1.pdf)

| Cấp | Số dạng | Các phần thi theo thứ tự (phút) |
| --- | ---: | --- |
| N5 | 14 | Từ vựng 20 → Ngữ pháp và đọc 40 → Nghe 30 |
| N4 | 15 | Từ vựng 25 → Ngữ pháp và đọc 55 → Nghe 35 |
| N3 | 17 | Từ vựng 30 → Ngữ pháp và đọc 70 → Nghe 40 |
| N2 | 19 | Từ vựng, ngữ pháp và đọc 105 → Nghe 50 |
| N1 | 18 | Từ vựng, ngữ pháp và đọc 110 → Nghe 55 |

### Ghép câu hỏi theo nhóm

- `question_groups` và `stimuli` lưu nhóm câu và ngữ liệu theo thứ tự. Một nhóm có thể chứa câu độc lập hoặc nhiều câu dùng chung bài đọc, ảnh hay audio. Câu hỏi và lựa chọn nằm trong `questions` và `question_options`. Ghi cả câu và lựa chọn trong cùng transaction vì khóa ngoại đáp án được kiểm tra khi commit.
- Nội dung câu hỏi lưu theo khối JSON để giữ văn bản, furigana, bảng, ảnh và audio. `target_ref_id` trỏ đến đoạn gạch chân, ô trống hoặc dấu ★ trong nhóm. Câu sắp xếp cần một node `star`, ba node `blank` cùng mảng và bốn lựa chọn có nội dung.
- `bank_ready_groups` kiểm tra nhóm đã có đủ nội dung để ghép đề. `jlpt_options_valid` kiểm tra số lựa chọn. Đề JLPT dùng bốn lựa chọn cho các dạng thông thường, ba lựa chọn chỉ hiện số cho nghe phản hồi nhanh và chọn lời nói theo tình huống.
- `assets` lưu metadata của từng tệp hình hoặc audio, gồm đường dẫn, MIME type, kích thước và SHA-256. Khi cập nhật media, lưu tệp mới bằng khóa mới và giữ tệp cũ cho các đề đã phát.

### Chọn câu và chấm điểm

- Chế độ `total` ghép theo tổng số câu ở các mức khó từ 1 đến 5. Với đề JLPT, công cụ lấp đủ các phần thi theo cấp độ và giữ nguyên nhóm câu.
- Chế độ `by_type` của phòng `custom` dùng `exam_available_types` để lấy các dạng phù hợp với cấp độ và chủ đề. Ghi chỉ tiêu vào `exam_type_quotas` theo mức khó cụ thể hoặc `NULL` cho mọi mức. Các dạng từ vựng, chọn mẫu ngữ pháp và sắp xếp ★ đếm theo câu. Đọc hiểu, nghe hiểu và ngữ pháp trong văn bản đếm theo bài. `exam_type_quota_shortages` liệt kê các chỉ tiêu thiếu dữ liệu. Khi bắt đầu, `question_count` được tính từ số câu thực tế.
- Khi nhập đề soạn sẵn, ghi các phần vào `exam_sections`, lấy nội dung từ `bank_group_payloads`, ghi các nhóm theo thứ tự vào `exam_groups` và cập nhật `started_at` trong cùng transaction. Khi đề bắt đầu, SQLite khóa bản sao của đề, gồm thứ tự, ngữ liệu, lựa chọn và đáp án.
- Server kiểm tra quyền thành viên trước khi phát đề. Dùng `exam_section_payload`, `exam_group_payload` và `exam_payload` để lấy nội dung của phần đang thi. Việc xem đáp án qua `exam_group_review` yêu cầu kiểm tra quyền.
- `room_results` và `attempt_history` tính số câu đúng từ bản đề đã phát. Cập nhật phòng bằng `UPDATE` để giữ nguyên quan hệ khóa ngoại với bài làm.

## Kiểm thử

Chạy từ thư mục gốc repo.

```sh
python3 -B -m unittest discover -s server/sql -v
```

Bộ kiểm thử tạo database trong bộ nhớ và kiểm tra 21 dạng JLPT, việc ghép đề theo tổng số câu hoặc theo dạng bài, tính điểm, giới hạn thời gian, khóa đề đã phát, phiên đăng nhập, role và revision đáp án.

DB tạo mới bằng init_db.py luôn có bốn chủ đề Từ vựng, Ngữ pháp, Đọc hiểu và Nghe hiểu, kể cả khi không dùng --demo. UI/API không cho thêm hoặc đổi tên chủ đề. Lệnh khởi tạo không thay DB hiện hữu; không cần tạo lại hay seed lại DB khi cập nhật giao diện này.


## Thêm riêng 22 media mẫu

```sh
python3 server/sql/seed_mock_media.py server/data/nihonquiz.sqlite --media-root server/data/media
python3 -B -m unittest discover -s server/sql -p test_seed_mock_media.py -v
```

Thêm 11 PNG và 11 WAV tiếng Nhật từ demo-assets/media-pack-v1, không thêm/sửa câu hỏi, nhóm, đề hoặc tài khoản. Nội dung gồm đồng hồ, giờ mở cửa, thực đơn, sơ đồ trường, lịch tàu, tuyến xe buýt, thời khóa biểu, thời tiết, nội quy thư viện, mua sắm và kế hoạch tuần. Script tự sao lưu SQLite vào data/backups trước lần thêm đầu tiên; tệp/metadata cũ giữ nguyên. ID/đường dẫn theo digest: chạy lại không tạo trùng, file/metadata xung đột trả lỗi thay vì ghi đè. Cần truyền đúng media-root đang dùng bởi server. Chỉ bấm Tải lại media trên client, không cần seed lại kho câu hỏi hoặc khởi động lại server.
