#define _POSIX_C_SOURCE 200809L
/* T09.2.4 - Đinh Văn Phạm Việt: kiểm tra ghi câu đơn và giữ snapshot đề cũ trên fixture tương thích. */
#include "question_bank.h"
#include "database.h"
#include "clock.h"
#include "service_context.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define VIEW(s) (StringView){s, sizeof(s)-1}
#define EXPECT(call, expected) do { AppErrorCode got=(call); if(got!=(expected)) { \
    fprintf(stderr,"line %d: expected %s, got %s\n",__LINE__,app_error_code_string(expected),app_error_code_string(got)); } \
    assert(got==(expected)); } while(0)
#define OK(call) EXPECT(call,APP_OK)
static ServiceContext services;
static RequestContext admin, user, anonymous;
static int64_t now;
static BankOptionInput options[4];
static BankQuestionInput question;
static BankEntryInput input;
static const char doc[]="{\"blocks\":[{\"type\":\"text\",\"text\":\"問題\"}]}";

/* Fault injection chỉ có trong executable test, không thêm hook vào code production. */
static size_t calloc_until_failure;
void *__real_calloc(size_t count, size_t size);
/**
 * @brief Thay <code>calloc()</code> trong bài test để điều khiển hoặc quan sát lời gọi thật.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @param[in] size Số byte của đối tượng hoặc vùng dữ liệu được truyền vào.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
void *__wrap_calloc(size_t count, size_t size)
{
    if(calloc_until_failure && --calloc_until_failure==0) return NULL;
    return __real_calloc(count,size);
}
static json_malloc_t json_original_malloc;
static json_free_t json_original_free;
static size_t json_calls, json_fail_at, json_failures;
/**
 * @brief Tính hoặc chuyển JSON <code>fault</code> <code>malloc</code> dùng trong
 *   bank_write_test.
 * @param[in] size Số byte của đối tượng hoặc vùng dữ liệu được truyền vào.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
static void *json_fault_malloc(size_t size)
{
    if(++json_calls>=json_fail_at) { ++json_failures; errno=ENOMEM; return NULL; }
    return json_original_malloc(size);
}
/**
 * @brief Bắt đầu JSON <code>fault</code>.
 * @param[in] fail_at Giá trị <code>fail</code> <code>at</code> do bên gọi truyền vào.
 */
static void json_fault_start(size_t fail_at)
{
    json_calls=0; json_failures=0; json_fail_at=fail_at;
    json_get_alloc_funcs(&json_original_malloc,&json_original_free);
    json_set_alloc_funcs(json_fault_malloc,json_original_free);
}
/**
 * @brief Tính hoặc chuyển JSON <code>fault</code> <code>stop</code> dùng trong
 *   bank_write_test.
 */
static void json_fault_stop(void)
{ json_set_alloc_funcs(json_original_malloc,json_original_free); }

/**
 * @brief Tính hoặc chuyển SQLite cơ sở dữ liệu dùng trong bank_write_test.
 * @param[in,out] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác
 *   này.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 */
static void sql_db(sqlite3 *db,const char *query)
{
    char *message=NULL; int rc=sqlite3_exec(db,query,NULL,NULL,&message);
    if(rc!=SQLITE_OK) fprintf(stderr,"Fixture: %s\n",message);
    sqlite3_free(message); assert(rc==SQLITE_OK);
}
/**
 * @brief Tính hoặc chuyển SQLite dùng trong bank_write_test.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 */
static void sql(const char *query) { sql_db(services.db,query); }
/**
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong bank_write_test.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @return Giá trị số đã tính cho <code>scalar</code>.
 */
static int64_t scalar(const char *query)
{
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,query,-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_ROW); int64_t value=sqlite3_column_int64(stmt,0);
    sqlite3_finalize(stmt); return value;
}
/**
 * @brief Tính hoặc chuyển <code>load</code> dùng trong bank_write_test.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 */
static void load(const char *path)
{
    FILE *file=fopen(path,"rb"); assert(file && !fseek(file,0,SEEK_END)); long size=ftell(file); assert(size>0); rewind(file);
    char *bytes=calloc((size_t)size+1,1); assert(bytes && fread(bytes,1,(size_t)size,file)==(size_t)size);
    fclose(file); sql(bytes); free(bytes);
}
/**
 * @brief Gắn người dùng.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in,out] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền
 *   khi cần.
 */
static void bind_user(int64_t id,RequestContext *context)
{
    SessionRecord record={0}; SessionCredentials credentials={0}; SessionBindingChange change={0};
    OK(database_begin_immediate(services.db)); OK(repo_create_session_tx(services.db,id,now,&record,&credentials,NULL));
    OK(database_commit(services.db)); OK(session_bind_connection(services.sessions,&record,context->connection,&change,NULL));
    session_credentials_clear(&credentials); context->has_session=true;
}
/**
 * @brief Chuẩn bị <code>setup</code> cho các ca kiểm thử gọi hàm này.
 */
static void setup(void)
{
    services=(ServiceContext){0}; assert(sqlite3_open(":memory:",&services.db)==SQLITE_OK);
    load("../build/test-schema.sql"); load("../sql/demo.sql"); sql("UPDATE users SET role='admin' WHERE id=1;");

    now=clock_unix_seconds(); OK(session_registry_create(&services.sessions,NULL));
    admin=(RequestContext){.connection={1,1},.hello_complete=true}; user=(RequestContext){.connection={2,1},.hello_complete=true};
    anonymous=(RequestContext){.connection={3,1},.hello_complete=true}; bind_user(1,&admin); bind_user(2,&user);
    for(size_t i=0;i<4;++i) options[i]=(BankOptionInput){(int64_t)i+1,OPTION_CONTENT,VIEW(doc)};
    question=(BankQuestionInput){.position=1,.topic_id=1,.difficulty=1,.prompt_json=VIEW(doc),
        .correct_option_position=2,.is_active=true,.options=options,.option_count=2};
    input=(BankEntryInput){.instructions_json=VIEW("{\"blocks\":[]}"),.is_active=true,.question=&question};
}
/**
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong bank_write_test.
 */
static void teardown(void)
{
    assert(sqlite3_get_autocommit(services.db)); assert(!sqlite3_next_stmt(services.db,NULL));
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db)==SQLITE_OK);
}
/**
 * @brief Tính hoặc chuyển <code>create</code> dùng trong bank_write_test.
 * @return Giá trị kiểu <code>BankWriteResult</code> tương ứng với kết quả xử lý.
 */
static BankWriteResult create(void)
{ BankWriteResult out={0}; OK(service_bank_create_question(&services,&admin,&input,now,&out,NULL)); return out; }
/**
 * @brief Tính hoặc chuyển không hợp lệ dùng trong bank_write_test.
 * @param[in] expected Giá trị dự kiến để so với kết quả thực tế.
 */
static void invalid(AppErrorCode expected)
{
    int64_t before=scalar("SELECT count(*) FROM bank_question_details"); BankWriteResult out={0};
    EXPECT(service_bank_create_question(&services,&admin,&input,now,&out,NULL),expected);
    assert(!out.question_id && scalar("SELECT count(*) FROM bank_question_details")==before && sqlite3_get_autocommit(services.db));
}

/**
 * @brief Kiểm chứng <code>create</code> <code>replace</code> bằng dữ liệu thử.
 */
static void test_create_replace(void)
{
    BankWriteResult result=create(); assert(result.question_id>34 && !result.created_version && !result.previous_question_id.has_value);
    BankEntryDetail entry={0}; OK(service_bank_get_question(&services,&admin,result.question_id,now,&entry,NULL));
    assert(entry.readiness.eligible_now && !entry.is_referenced && entry.question->correct_option_position==2);
    bank_entry_detail_free(&entry);
    input.transcript=VIEW(""); input.difficulty=(NullableInt){true,5}; question.topic_id=2;
    question.option_count=3; question.correct_option_position=3;
    /* Mảng không theo thứ tự vẫn lưu/đọc theo position. */
    BankOptionInput swap=options[0]; options[0]=options[2]; options[2]=swap;
    BankStimulusInput stimuli[]={{2,VIEW(""),VIEW(doc)},{1,{0},VIEW(doc)}};
    input.stimuli=stimuli; input.stimulus_count=2;
    BankWriteResult updated={0}; OK(service_bank_update_question(&services,&admin,result.question_id,&input,now,&updated,NULL));
    assert(updated.question_id==result.question_id && !updated.created_version && !updated.previous_question_id.has_value);
    OK(service_bank_get_question(&services,&admin,result.question_id,now,&entry,NULL));
    assert(entry.transcript.data && !entry.transcript.length && entry.difficulty.value==5 && entry.stimulus_count==2);
    assert(entry.stimuli[0].position==1 && !entry.stimuli[0].label.data && entry.stimuli[1].label.data);
    assert(entry.question->option_count==3 && entry.question->options[0].position==1 && entry.question->topic_id==2);
    bank_entry_detail_free(&entry);
    /* Xóa lựa chọn cũ cùng đổi đáp án đúng, không để lại options/câu mồ côi. */
    question.correct_option_position=1; question.option_count=1; options[0].position=1; input.is_active=false;
    input.stimuli=NULL; input.stimulus_count=0;
    OK(service_bank_update_question(&services,&admin,result.question_id,&input,now,&updated,NULL));
    OK(service_bank_get_question(&services,&admin,result.question_id,now,&entry,NULL));
    assert(!entry.is_active && !entry.readiness.eligible_now && entry.question->option_count==1 && !entry.stimulus_count);
    bank_entry_detail_free(&entry); assert(!scalar("SELECT count(*) FROM pragma_foreign_key_check"));
}

/**
 * @brief Kiểm chứng <code>drafts</code> <code>and</code> điều kiện sẵn sàng bằng dữ liệu thử.
 */
static void test_drafts_and_readiness(void)
{
    input.question=NULL; input.is_active=false; invalid(APP_INVALID_PAYLOAD);
    input.is_active=true; invalid(APP_INVALID_PAYLOAD);
    input.question=&question;
    question.jlpt_level=LEVEL_N5; question.question_type=QUESTION_KANJI_READING;
    BankWriteResult result=create(); BankEntryDetail entry={0};
    OK(service_bank_get_question(&services,&admin,result.question_id,now,&entry,NULL));
    assert(entry.readiness.eligible_now && entry.readiness.jlpt_options_valid.has_value && !entry.readiness.jlpt_options_valid.value);
    bank_entry_detail_free(&entry);
    question.question_type=QUESTION_LISTENING_QUICK; question.prompt_json=VIEW("{\"blocks\":[]}");
    invalid(APP_INVALID_PAYLOAD); input.is_active=false; create(); input.is_active=true;
    input.instructions_json=VIEW("{\"blocks\":[{\"type\":\"audio\",\"asset_version_id\":\"demo-quick-v1\"}]}");
    invalid(APP_INVALID_PAYLOAD); /* Audio hướng dẫn không thay ngữ liệu/prompt nghe. */
    question.prompt_json=input.instructions_json; create();
    question.option_count=3;
    for(size_t i=0;i<3;++i) { options[i].presentation=OPTION_NUMBER_ONLY; options[i].content_json=(StringView){0}; }
    result=create(); OK(service_bank_get_question(&services,&admin,result.question_id,now,&entry,NULL));
    assert(entry.readiness.jlpt_options_valid.has_value && entry.readiness.jlpt_options_valid.value); bank_entry_detail_free(&entry);
    question.option_count=2;
    for(size_t i=0;i<3;++i) { options[i].presentation=OPTION_CONTENT; options[i].content_json=VIEW(doc); }
    question.question_type=QUESTION_READING_SHORT; question.prompt_json=VIEW(doc); input.instructions_json=VIEW("{\"blocks\":[]}");
    invalid(APP_INVALID_PAYLOAD);
    BankStimulusInput stimulus={1,{0},VIEW(doc)}; input.stimuli=&stimulus; input.stimulus_count=1; create();
}

/**
 * @brief Kiểm chứng <code>validation</code> bằng dữ liệu thử.
 */
static void test_validation(void)
{
    BankValidation issues={0}; OK(bank_entry_validate_input(&input,&issues,NULL)); assert(!issues.count);
    question.difficulty=0; EXPECT(bank_entry_validate_input(&input,&issues,NULL),APP_INVALID_PAYLOAD);
    assert(issues.count && issues.items[0].field.data && issues.items[0].message.data); bank_validation_free(&issues);
    question.difficulty=1; question.correct_option_position=3; invalid(APP_INVALID_PAYLOAD); question.correct_option_position=2;
    options[1].position=1; invalid(APP_INVALID_PAYLOAD); options[1].position=3; invalid(APP_INVALID_PAYLOAD); options[1].position=2;
    options[0].presentation=(OptionPresentation)99; invalid(APP_INVALID_PAYLOAD); options[0].presentation=OPTION_NUMBER_ONLY;
    invalid(APP_INVALID_PAYLOAD); options[0].content_json=(StringView){0}; create(); options[0].presentation=OPTION_CONTENT; options[0].content_json=VIEW(doc);
    question.jlpt_level=LEVEL_N5; invalid(APP_INVALID_PAYLOAD); question.question_type=QUESTION_KANJI_READING;
    question.jlpt_level=(JlptLevel)99; invalid(APP_INVALID_PAYLOAD); question.jlpt_level=LEVEL_NONE; question.question_type=QUESTION_TYPE_NONE;
    question.target_ref_id=VIEW("missing"); invalid(APP_INVALID_PAYLOAD);
    question.prompt_json=VIEW("{\"blocks\":[{\"type\":\"blank\",\"id\":\"missing\"}]}"); create();
    input.instructions_json=question.prompt_json; invalid(APP_INVALID_PAYLOAD); /* ID phải duy nhất trong nội dung câu. */
    input.instructions_json=VIEW("{\"blocks\":[]}"); question.target_ref_id=(StringView){0};
    question.prompt_json=VIEW("{\"blocks\":[{\"type\":\"unknown\"}]}"); invalid(APP_INVALID_PAYLOAD);
    question.prompt_json=VIEW("{\"blocks\":[],\"blocks\":[]}"); invalid(APP_INVALID_PAYLOAD);
    question.prompt_json=VIEW(doc); input.transcript=VIEW("bad\0text"); invalid(APP_INVALID_PAYLOAD);
    input.transcript=VIEW("\xc0\xaf"); invalid(APP_INVALID_PAYLOAD); input.transcript=(StringView){NULL,1}; invalid(APP_INVALID_PAYLOAD);
}

/**
 * @brief Kiểm chứng <code>extensions</code> bằng dữ liệu thử.
 */
static void test_v1_extensions(void)
{
    question.prompt_json=VIEW("{\"extra\":{\"metadata\":1},\"blocks\":[{\"type\":\"paragraph\",\"extra\":{\"future\":true},"
        "\"children\":[{\"type\":\"text\",\"text\":\"kept\",\"extra\":{\"data\":1}}]}]}");
    BankWriteResult out=create(); BankEntryDetail detail={0}; OK(service_bank_get_question(&services,&admin,out.question_id,now,&detail,NULL));
    assert(detail.readiness.eligible_now && strstr(detail.question->prompt.json.data,"kept"));
    assert(!strstr(detail.question->prompt.json.data,"extra")); bank_entry_detail_free(&detail);
}

/**
 * @brief Kiểm chứng <code>links</code> bằng dữ liệu thử.
 */
static void test_links(void)
{
    BankValidation issues={0}; EXPECT(bank_entry_validate_links_tx(services.db,&input,&issues,NULL),APP_INVALID_STATE);
    question.topic_id=999; invalid(APP_INVALID_PAYLOAD); question.topic_id=1;
    question.jlpt_level=LEVEL_N5; question.question_type=QUESTION_WORD_FORMATION; invalid(APP_INVALID_PAYLOAD);
    question.jlpt_level=LEVEL_NONE; question.question_type=QUESTION_TYPE_NONE;
    question.prompt_json=VIEW("{\"blocks\":[{\"type\":\"paragraph\",\"children\":[{\"type\":\"image\",\"asset_version_id\":\"missing\"}]}]}");
    invalid(APP_ASSET_NOT_FOUND);
    question.prompt_json=VIEW("{\"blocks\":[{\"type\":\"image\",\"asset_version_id\":\"demo-quick-v1\"}]}"); invalid(APP_INVALID_PAYLOAD);
    question.prompt_json=VIEW("{\"blocks\":[{\"type\":\"image\",\"asset_version_id\":\"demo-library-v1\"}]}"); create();
    OK(database_begin_read(services.db)); OK(bank_entry_validate_links_tx(services.db,&input,&issues,NULL));
    OK(database_commit(services.db)); assert(!issues.count); bank_validation_free(&issues);
}

/**
 * @brief Kiểm chứng <code>star</code> bằng dữ liệu thử.
 */
static void test_star(void)
{
    question.jlpt_level=LEVEL_N3; question.question_type=QUESTION_SENTENCE_COMPOSITION; question.option_count=4;
    question.target_ref_id=VIEW("answer"); question.prompt_json=VIEW("{\"blocks\":[{\"type\":\"paragraph\",\"children\":["
        "{\"type\":\"blank\",\"id\":\"a\"},{\"type\":\"star\",\"id\":\"answer\"},"
        "{\"type\":\"blank\",\"id\":\"b\"},{\"type\":\"blank\",\"id\":\"c\"}]}]}"); create();
    question.option_count=3; invalid(APP_INVALID_PAYLOAD); question.option_count=4;
    question.target_ref_id=VIEW("a"); invalid(APP_INVALID_PAYLOAD); question.target_ref_id=VIEW("answer");
    question.prompt_json=VIEW("{\"blocks\":[{\"type\":\"star\",\"id\":\"answer\"}]}"); invalid(APP_INVALID_PAYLOAD);
    input.is_active=false; create(); /* Bản nháp chưa đủ bốn slot vẫn thỏa CHECK/FK. */
}

/**
 * @brief Kiểm chứng <code>permissions</code> bằng dữ liệu thử.
 */
static void test_permissions(void)
{
    BankWriteResult out={0};
    EXPECT(service_bank_create_question(&services,&anonymous,NULL,now,&out,NULL),APP_AUTH_REQUIRED);
    EXPECT(service_bank_update_question(&services,&user,999,NULL,now,&out,NULL),APP_FORBIDDEN);
    EXPECT(service_bank_update_question(&services,&admin,999,&input,now,&out,NULL),APP_QUESTION_NOT_FOUND);
    sql("UPDATE users SET role='user' WHERE id=1;"); EXPECT(service_bank_create_question(&services,&admin,&input,now,&out,NULL),APP_FORBIDDEN);
    sql("UPDATE users SET role='admin' WHERE id=1; UPDATE user_sessions SET revoked_at=created_at WHERE user_id=1;");
    EXPECT(service_bank_create_question(&services,&admin,&input,now,&out,NULL),APP_INVALID_SESSION);
}

/**
 * @brief Kiểm chứng <code>expiry</code> <code>and</code> <code>nested</code> bằng dữ liệu
 *   thử.
 */
static void test_expiry_and_nested(void)
{
    BankWriteResult out={0};
    EXPECT(service_bank_create_question(&services,&admin,&input,now+86400,&out,NULL),APP_INVALID_SESSION);
    OK(database_begin_immediate(services.db));
    EXPECT(service_bank_create_question(&services,&admin,&input,now,&out,NULL),APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db)); OK(database_rollback(services.db));
    int64_t id=0; EXPECT(repo_bank_create_question_tx(services.db,&input,&id,NULL),APP_INVALID_STATE);
    EXPECT(repo_bank_update_question_tx(services.db,999,&input,NULL),APP_INVALID_STATE);
}

/**
 * @brief Kiểm chứng <code>referenced</code> <code>versions</code> bằng dữ liệu thử.
 */
static void test_referenced_versions(void)
{
    sql("CREATE TEMP TABLE snapshots_before AS SELECT * FROM exam_snapshots;"
        "CREATE TEMP TABLE history_before AS SELECT * FROM attempt_history;"
        "CREATE TEMP TABLE questions_before AS SELECT * FROM questions;");
    int64_t finished=scalar("SELECT entry_id FROM exam_snapshots WHERE exam_id=10 LIMIT 1");
    BankWriteResult out={0}; OK(service_bank_update_question(&services,&admin,finished,&input,now,&out,NULL));
    assert(out.created_version && out.previous_question_id.value==finished && out.question_id!=finished);
    assert(!scalar("SELECT count(*) FROM bank_question_details g WHERE g.is_active=1 AND g.id IN(SELECT entry_id FROM exam_snapshots WHERE exam_id=10 LIMIT 1)"));
    EXPECT(service_bank_update_question(&services,&admin,999999,&input,now,&out,NULL), APP_QUESTION_NOT_FOUND);
    EXPECT(service_bank_update_question(&services,&admin,30,&input,now,&out,NULL), APP_INVALID_STATE);
    EXPECT(service_bank_update_question(&services,&admin,31,&input,now,&out,NULL), APP_INVALID_STATE);
    assert(scalar("SELECT is_active FROM bank_question_details WHERE id=30")==1);
    assert(scalar("SELECT is_active FROM bank_question_details WHERE id=31")==1);
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM exam_snapshots EXCEPT SELECT * FROM snapshots_before)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM snapshots_before EXCEPT SELECT * FROM exam_snapshots)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM attempt_history EXCEPT SELECT * FROM history_before)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM history_before EXCEPT SELECT * FROM attempt_history)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM questions_before EXCEPT SELECT * FROM questions)"));
    OK(database_begin_immediate(services.db));
    EXPECT(repo_bank_update_question_tx(services.db,31,&input,NULL),APP_INVALID_STATE); OK(database_rollback(services.db));
}

/**
 * @brief Tính hoặc chuyển <code>veto</code> chốt giao dịch dùng trong bank_write_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>veto</code> chốt giao dịch.
 */
static int veto_commit(void *unused) { (void)unused; return 1; }
/**
 * @brief Kiểm chứng chốt giao dịch <code>and</code> ghi hủy giao dịch bằng dữ liệu thử.
 */
static void test_commit_and_write_rollback(void)
{
    int64_t finished = scalar("SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10");
    BankWriteResult original=create(), out={0};
    int64_t before=scalar("SELECT count(*) FROM bank_question_details");
    sql("CREATE TRIGGER fail_options BEFORE INSERT ON question_options BEGIN SELECT RAISE(ABORT,'test write failure'); END;");
    question.topic_id=2; EXPECT(service_bank_update_question(&services,&admin,original.question_id,&input,now,&out,NULL),APP_INVALID_PAYLOAD);
    BankEntryDetail detail={0}; OK(service_bank_get_question(&services,&admin,original.question_id,now,&detail,NULL));
    assert(detail.question->topic_id==1 && detail.question->option_count==2); bank_entry_detail_free(&detail);
    sql("DROP TRIGGER fail_options;");
    /* FK hoãn: xóa lựa chọn đúng bằng trigger sau INSERT, chỉ COMMIT mới phát hiện. */
    sql("CREATE TRIGGER lose_correct AFTER INSERT ON question_options WHEN NEW.position=2 BEGIN "
        "DELETE FROM question_options WHERE question_id=NEW.question_id AND position=2; END;");
    input.is_active=false; invalid(APP_INVALID_PAYLOAD);
    EXPECT(service_bank_update_question(&services,&admin,finished,&input,now,&out,NULL),APP_INVALID_PAYLOAD);
    assert(scalar("SELECT is_active FROM bank_question_details WHERE id=(SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10)")==1);
    assert(scalar("SELECT count(*) FROM bank_question_details")==before); sql("DROP TRIGGER lose_correct;");
    sqlite3_commit_hook(services.db,veto_commit,NULL);
    EXPECT(service_bank_update_question(&services,&admin,finished,&input,now,&out,NULL),APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db,NULL,NULL);
    assert(!out.question_id && scalar("SELECT is_active FROM bank_question_details WHERE id=(SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10)")==1);
    assert(scalar("SELECT count(*) FROM bank_question_details")==before);
}

/**
 * @brief Kiểm chứng khung bản tin <code>limit</code> bằng dữ liệu thử.
 */
static void test_frame_limit(void)
{
    int64_t finished = scalar("SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10");
    size_t size=NQ_MAX_FRAME_BYTES; char *text=malloc(size+1); assert(text); memset(text,'a',size); text[size]=0;
    BankWriteResult original=create(); size_t low=0,high=size;
    /* Tìm đúng biên chấp nhận, gồm metadata và envelope đọc lại, thay vì đo riêng transcript. */
    while(low<high) {
        size_t mid=low+(high-low+1)/2; input.transcript=(StringView){text,mid}; BankWriteResult out={0};
        AppErrorCode code=service_bank_update_question(&services,&admin,original.question_id,&input,now,&out,NULL);
        if(code==APP_OK) low=mid;
        else { assert(code==APP_PAYLOAD_TOO_LARGE && !out.question_id); high=mid-1; }
    }
    assert(low>size-2000 && low<size);
    input.transcript=(StringView){text,low+1}; BankValidation issues={0};
    OK(bank_entry_validate_input(&input,&issues,NULL)); bank_validation_free(&issues); /* Input vẫn vừa; output đọc mới chạm trần. */
    BankWriteResult out={0}; EXPECT(service_bank_update_question(&services,&admin,original.question_id,&input,now,&out,NULL),APP_PAYLOAD_TOO_LARGE);
    BankEntryDetail detail={0}; OK(service_bank_get_question(&services,&admin,original.question_id,now,&detail,NULL));
    assert(detail.transcript.length==low); bank_entry_detail_free(&detail);
    ProtocolRequest request={.version=1,.action=ACTION_BANK_GET_QUESTION};
    memset(request.request_id,'x',NQ_MAX_REQUEST_ID_BYTES); strcpy(request.action_name,"BANK_GET_QUESTION");
    request.payload=json_pack("{s:I}","question_id",(json_int_t)original.question_id); assert(request.payload);
    ProtocolResponse response={0}; EventBatch events={0};
    OK(handle_bank_get_question(&services,&admin,&request,now,&response,&events,NULL)); response.server_time=NQ_MAX_SAFE_INTEGER;
    OwnedBytes encoded={0}; OK(protocol_response_encode(&response,&encoded,NULL)); assert(encoded.length==NQ_MAX_FRAME_BYTES);
    owned_bytes_free(&encoded); protocol_response_free(&response); protocol_request_free(&request); assert(!events.count);
    int64_t before=scalar("SELECT count(*) FROM bank_question_details"); input.transcript.length=size;
    BankWriteResult rejected={0}; EXPECT(service_bank_update_question(&services,&admin,finished,&input,now,&rejected,NULL),APP_PAYLOAD_TOO_LARGE);
    assert(!rejected.question_id && scalar("SELECT is_active FROM bank_question_details WHERE id=(SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10)")==1);
    assert(scalar("SELECT count(*) FROM bank_question_details")==before); free(text);
}

/**
 * @brief Kiểm chứng <code>large</code> câu hỏi bằng dữ liệu thử.
 */
static void test_missing_question(void)
{
    input.question=NULL; invalid(APP_INVALID_PAYLOAD);
}

/**
 * @brief Kiểm chứng <code>busy</code> bằng dữ liệu thử.
 */
static void test_busy(void)
{
    char path[]="/tmp/nihonquiz-bank-write-XXXXXX"; int fd=mkstemp(path); assert(fd>=0); close(fd);
    sqlite3 *file=NULL,*other=NULL; assert(sqlite3_open(path,&file)==SQLITE_OK);
    sqlite3_backup *copy=sqlite3_backup_init(file,"main",services.db,"main"); assert(copy);
    assert(sqlite3_backup_step(copy,-1)==SQLITE_DONE); assert(sqlite3_backup_finish(copy)==SQLITE_OK);
    assert(sqlite3_open(path,&other)==SQLITE_OK); sql_db(file,"PRAGMA foreign_keys=ON;");
    sql_db(other,"BEGIN IMMEDIATE;"); ServiceContext target=services; target.db=file; BankWriteResult out={0};
    EXPECT(service_bank_create_question(&target,&admin,&input,now,&out,NULL),APP_SERVER_BUSY);
    assert(!out.question_id && sqlite3_get_autocommit(file)); sql_db(other,"ROLLBACK;");
    OK(service_bank_create_question(&target,&admin,&input,now,&out,NULL)); assert(out.question_id);
    assert(sqlite3_close(other)==SQLITE_OK && sqlite3_close(file)==SQLITE_OK); assert(!unlink(path));
}

/**
 * @brief Tính hoặc chuyển <code>fail</code> <code>after</code> <code>old</code> câu hỏi
 *   <code>disabled</code> dùng trong bank_write_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] operation Giá trị <code>operation</code> do bên gọi truyền vào.
 * @param[in] db Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] table Chuỗi hoặc dãy byte <code>table</code> do bên gọi cung cấp.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 */
static void fail_after_old_group_disabled(void *target,int operation,const char *db,const char *table,sqlite3_int64 id)
{
    (void)db;
    if(operation==SQLITE_UPDATE && !strcmp(table,"bank_question_details") && id==*(const int64_t *)target) json_fail_at=json_calls+1;
}

/**
 * @brief Kiểm chứng <code>allocation</code> <code>errors</code> bằng dữ liệu thử.
 */
static void test_allocation_errors(void)
{
    int64_t finished = scalar("SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10");
    input.transcript=VIEW("transcript"); input.difficulty=(NullableInt){true,2};
    BankStimulusInput stimulus={1,VIEW("label"),VIEW(doc)}; input.stimuli=&stimulus; input.stimulus_count=1;
    question.jlpt_level=LEVEL_N5; question.question_type=QUESTION_KANJI_READING;
    question.target_ref_id=VIEW("mark");
    question.prompt_json=VIEW("{\"blocks\":[{\"type\":\"marked_text\",\"id\":\"mark\",\"text\":\"問題\",\"underline\":true}]}");
    /* Quét mọi điểm cấp phát JSON: dựng mảng/object/chuỗi, parse document, dump và map target. */
    BankValidation issues={0}; json_fault_start(SIZE_MAX);
    AppErrorCode code=bank_entry_validate_input(&input,&issues,NULL); size_t allocations=json_calls;
    json_fault_stop(); EXPECT(code,APP_OK); assert(allocations>30 && !issues.count);
    size_t checked=0;
    for(size_t fail_at=1;fail_at<=allocations;++fail_at) {
        json_fault_start(fail_at);
        code=bank_entry_validate_input(&input,&issues,NULL); size_t failures=json_failures;
        json_fault_stop();
        if(failures) {
            if(code!=APP_INTERNAL_ERROR) fprintf(stderr,"JSON allocation failure at %zu/%zu (%zu failures)\n",fail_at,allocations,failures);
            EXPECT(code,APP_INTERNAL_ERROR); ++checked; assert(!issues.items && !issues.count);
        }
        else EXPECT(code,APP_OK);
        bank_validation_free(&issues);
    }
    assert(checked>30);
    /* Kiểm tra lỗi cấp phát bitmap vị trí của ngữ liệu và lựa chọn. */
    for(size_t fail_at=1;fail_at<=2;++fail_at) {
        calloc_until_failure=fail_at;
        code=bank_entry_validate_input(&input,&issues,NULL);
        assert(!calloc_until_failure); calloc_until_failure=0;
        EXPECT(code,APP_INTERNAL_ERROR); assert(!issues.items && !issues.count);
    }
    /* Service cũng giữ đúng mã lỗi, không ghi câu khi allocation đầu tiên thất bại. */
    BankWriteResult out={0}; int64_t before=scalar("SELECT count(*) FROM bank_question_details");
    json_fault_start(1); code=service_bank_create_question(&services,&admin,&input,now,&out,NULL); json_fault_stop();
    EXPECT(code,APP_INTERNAL_ERROR); assert(!out.question_id && sqlite3_get_autocommit(services.db));
    assert(scalar("SELECT count(*) FROM bank_question_details")==before);
    /* Quét thêm service để bao phủ cả bind document, đọc lại và encoder trước COMMIT. */
    json_fault_start(SIZE_MAX); code=service_bank_create_question(&services,&admin,&input,now,&out,NULL);
    allocations=json_calls; json_fault_stop(); EXPECT(code,APP_OK); ++before;
    for(size_t fail_at=1;fail_at<=allocations;++fail_at) {
        out=(BankWriteResult){0}; json_fault_start(fail_at);
        code=service_bank_create_question(&services,&admin,&input,now,&out,NULL); size_t failures=json_failures;
        json_fault_stop();
        if(failures) {
            if(code!=APP_INTERNAL_ERROR) fprintf(stderr,"Service JSON allocation failure at %zu/%zu\n",fail_at,allocations);
            EXPECT(code,APP_INTERNAL_ERROR); assert(!out.question_id);
        } else { EXPECT(code,APP_OK); ++before; }
        assert(scalar("SELECT count(*) FROM bank_question_details")==before && sqlite3_get_autocommit(services.db));
    }
    out=(BankWriteResult){0};
    /* Lỗi sau khi đã tạo bản mới/tắt bản cũ phải rollback cả hai thay đổi. */
    sqlite3_update_hook(services.db,fail_after_old_group_disabled,&finished); json_fault_start(SIZE_MAX);
    code=service_bank_update_question(&services,&admin,finished,&input,now,&out,NULL); size_t failures=json_failures;
    json_fault_stop(); sqlite3_update_hook(services.db,NULL,NULL);
    assert(failures); EXPECT(code,APP_INTERNAL_ERROR);
    assert(!out.question_id && scalar("SELECT is_active FROM bank_question_details WHERE id=(SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10)")==1);
    assert(scalar("SELECT count(*) FROM bank_question_details")==before && sqlite3_get_autocommit(services.db));
    OK(bank_entry_validate_input(&input,&issues,NULL)); assert(!issues.count); create();
}

/**
 * @brief Tạo document hợp lệ lồng paragraph, không phụ thuộc đường ghi cần kiểm tra.
 * @param[in] depth Giá trị <code>depth</code> do bên gọi truyền vào.
 * @param[in] leaf Chuỗi hoặc dãy byte <code>leaf</code> do bên gọi cung cấp.
 * @return Địa chỉ chuỗi hoặc dãy byte tương ứng với đầu vào.
 */
static char *nested_document(size_t depth, const char *leaf)
{
    json_t *node=json_loads(leaf,0,NULL); assert(node);
    for(size_t i=0;i<depth;++i) { node=json_pack("{s:s,s:[o]}","type","paragraph","children",node); assert(node); }
    json_t *document=json_pack("{s:[o]}","blocks",node); assert(document);
    char *bytes=json_dumps(document,JSON_COMPACT); assert(bytes); json_decref(document); return bytes;
}

/**
 * @brief Bind document vào fixture v6 để regression không dùng validator ghi khi dựng dữ
 *   liệu.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] document Chuỗi hoặc dãy byte nội dung có cấu trúc do bên gọi cung cấp.
 */
static void seed_document(const char *query, int64_t id, const char *document)
{
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,query,-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_bind_int64(stmt,1,id)==SQLITE_OK);
    assert(sqlite3_bind_text(stmt,2,document,-1,SQLITE_TRANSIENT)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_DONE); sqlite3_finalize(stmt);
}

/**
 * @brief Đọc rồi lưu nguyên aggregate nháp: không thêm trần 128 khác với luồng đọc DB v6.
 */
static void test_nested_draft_roundtrip(void)
{
    const size_t depths[]={129,256,480};
    for(size_t index=0;index<sizeof depths/sizeof *depths;++index) {
        input.is_active=false; BankWriteResult original=create();
        char *text=nested_document(depths[index],"{\"type\":\"text\",\"text\":\"深い資料\"}");
        char *prompt=nested_document(depths[index],"{\"type\":\"marked_text\",\"id\":\"deep-target\",\"text\":\"問題\",\"underline\":true}");
        char *media=nested_document(depths[index],"{\"type\":\"image\",\"asset_version_id\":\"demo-library-v1\",\"alt\":\"図\"}");
        OK(database_begin_immediate(services.db));
        seed_document("UPDATE bank_question_details SET instructions_json=?2 WHERE id=?1",original.question_id,text);
        seed_document("INSERT INTO stimuli(entry_id,position,label,content_json) VALUES(?1,1,'deep',?2)",original.question_id,text);
        seed_document("UPDATE questions SET prompt_json=?2,target_ref_id='deep-target' WHERE entry_id=?1",original.question_id,prompt);
        seed_document("UPDATE question_options SET content_json=?2 WHERE position=1 AND question_id IN "
            "(SELECT id FROM questions WHERE entry_id=?1)",original.question_id,media);
        OK(database_commit(services.db));
        BankEntryDetail entry={0}; OK(service_bank_get_question(&services,&admin,original.question_id,now,&entry,NULL));
        assert(entry.stimulus_count==1 && entry.asset_count==1);
        BankEntryEdit edit={0}; OK(bank_entry_prepare_edit(&entry,&edit,NULL));
        BankWriteResult updated={0}; OK(service_bank_update_question(&services,&admin,original.question_id,&edit.input,now,&updated,NULL));
        assert(updated.question_id==original.question_id && !updated.created_version && !updated.previous_question_id.has_value);
        BankEntryDetail reread={0}; OK(service_bank_get_question(&services,&admin,updated.question_id,now,&reread,NULL));
        assert(!reread.is_active && reread.asset_count==1 && reread.stimulus_count==1);
        assert(!strcmp(reread.instructions.json.data,text) && !strcmp(reread.stimuli[0].content.json.data,text));
        assert(!strcmp(reread.question->prompt.json.data,prompt));
        assert(!strcmp(reread.question->options[0].content.json.data,media));
        assert(!strcmp(reread.question->target_ref_id.data,"deep-target") && reread.question->correct_option_position==2);
        /* Không bỏ kiểm tra target chỉ để chấp nhận document lồng sâu. */
        edit.question->target_ref_id=VIEW("missing-target"); BankWriteResult rejected={0};
        EXPECT(service_bank_update_question(&services,&admin,original.question_id,&edit.input,now,&rejected,NULL),APP_INVALID_PAYLOAD);
        assert(!rejected.question_id && sqlite3_get_autocommit(services.db));
        bank_entry_edit_free(&edit); bank_entry_detail_free(&reread); bank_entry_detail_free(&entry); free(media); free(prompt); free(text);
    }
}

/**
 * @brief Đối chiếu nội dung/target/đáp án khi ID câu đổi sau thao tác lưu aggregate.
 * @param[in] before Giá trị <code>before</code> do bên gọi truyền vào.
 * @param[in] after Giá trị <code>after</code> do bên gọi truyền vào.
 */
static void assert_document_unchanged(const ContentDocument *before,const ContentDocument *after)
{
    json_t *a=json_loadb(before->json.data,before->json.length,JSON_REJECT_DUPLICATES,NULL);
    json_t *b=json_loadb(after->json.data,after->json.length,JSON_REJECT_DUPLICATES,NULL);
    assert(a && b && json_equal(a,b)); json_decref(a); json_decref(b);
}

/**
 * @brief So sánh field và document về nội dung, không phụ thuộc thứ tự key sau chuẩn hóa
 *   JSON.
 * @param[in] before Giá trị <code>before</code> do bên gọi truyền vào.
 * @param[in] after Giá trị <code>after</code> do bên gọi truyền vào.
 */
static void assert_question_unchanged(const BankQuestion *before,const BankQuestion *after)
{
    assert(before->position==after->position && before->topic_id==after->topic_id && before->jlpt_level==after->jlpt_level);
    assert(before->question_type==after->question_type && before->difficulty==after->difficulty && before->is_active==after->is_active);
    assert(before->correct_option_position==after->correct_option_position && before->option_count==after->option_count);
    assert_document_unchanged(&before->prompt,&after->prompt);
    assert((before->target_ref_id.data==NULL)==(after->target_ref_id.data==NULL));
    if(before->target_ref_id.data) assert(!strcmp(before->target_ref_id.data,after->target_ref_id.data));
    for(size_t i=0;i<before->option_count;++i) {
        assert(before->options[i].position==after->options[i].position && before->options[i].presentation==after->options[i].presentation);
        assert((before->options[i].content.json.data==NULL)==(after->options[i].content.json.data==NULL));
        if(before->options[i].content.json.data) assert_document_unchanged(&before->options[i].content,&after->options[i].content);
    }
}

/**
 * @brief Ngữ liệu v6 có position=2 vẫn ready: chuẩn hóa input biên tập, không sửa DTO
 *   đọc/snapshot cũ.
 */
static void test_gapped_stimuli_roundtrip(void)
{
    int64_t finished = scalar("SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10");
    sql("INSERT INTO stimuli(entry_id,position,content_json) SELECT min(entry_id),2,'{\"blocks\":[{\"type\":\"text\",\"text\":\"Stimulus\"}]}' FROM exam_snapshots WHERE exam_id=10;"
        "CREATE TEMP TABLE gap_snapshots AS SELECT * FROM exam_snapshots;"
        "CREATE TEMP TABLE gap_history AS SELECT * FROM attempt_history;");
    BankEntryDetail entry={0}; OK(service_bank_get_question(&services,&admin,finished,now,&entry,NULL));
    assert(entry.readiness.eligible_now && entry.is_referenced && entry.stimulus_count==1 && entry.stimuli[0].position==2);
    BankEntryEdit edit={0}; OK(bank_entry_prepare_edit(&entry,&edit,NULL));
    assert(entry.stimuli[0].position==2 && edit.input.stimuli[0].position==1);
    assert(edit.input.stimuli[0].content_json.data==entry.stimuli[0].content.json.data);
    BankValidation issues={0};
    edit.stimuli[0].position=2; EXPECT(bank_entry_validate_input(&edit.input,&issues,NULL),APP_INVALID_PAYLOAD);
    bank_validation_free(&issues); edit.stimuli[0].position=1;
    edit.input.transcript=VIEW("Only edit transcript");
    BankWriteResult updated={0}; OK(service_bank_update_question(&services,&admin,finished,&edit.input,now,&updated,NULL));
    assert(updated.created_version && updated.previous_question_id.value==finished && updated.question_id!=finished);
    BankEntryDetail reread={0}; OK(service_bank_get_question(&services,&admin,updated.question_id,now,&reread,NULL));
    assert(reread.readiness.eligible_now && reread.stimulus_count==1 && reread.stimuli[0].position==1);
    assert(!strcmp(reread.transcript.data,"Only edit transcript"));
    assert_document_unchanged(&reread.instructions,&entry.instructions);
    assert_document_unchanged(&reread.stimuli[0].content,&entry.stimuli[0].content);
    assert(reread.asset_count==entry.asset_count);
    assert_question_unchanged(entry.question,reread.question);
    assert(scalar("SELECT position FROM stimuli WHERE entry_id=(SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10)")==2 && !scalar("SELECT is_active FROM bank_question_details WHERE id=(SELECT min(entry_id) FROM exam_snapshots WHERE exam_id=10)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM exam_snapshots EXCEPT SELECT * FROM gap_snapshots)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM gap_snapshots EXCEPT SELECT * FROM exam_snapshots)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM attempt_history EXCEPT SELECT * FROM gap_history)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM gap_history EXCEPT SELECT * FROM attempt_history)"));
    bank_entry_edit_free(&edit); bank_entry_detail_free(&reread); bank_entry_detail_free(&entry);

    /* Nhiều ngữ liệu có vị trí không liên tiếp trên câu chưa tham chiếu: giữ thứ tự nội dung và ID câu. */
    BankStimulusInput stimuli[]={{1,VIEW("first"),VIEW(doc)},{2,VIEW("second"),VIEW("{\"blocks\":[{\"type\":\"blank\",\"id\":\"gap-target\"}]}")}};
    input.stimuli=stimuli; input.stimulus_count=2; question.target_ref_id=VIEW("gap-target"); BankWriteResult original=create();
    char query[256]; snprintf(query,sizeof query,"UPDATE stimuli SET position=7 WHERE entry_id=%lld AND position=2; "
        "UPDATE stimuli SET position=2 WHERE entry_id=%lld AND position=1;",(long long)original.question_id,(long long)original.question_id); sql(query);
    OK(service_bank_get_question(&services,&admin,original.question_id,now,&entry,NULL));
    assert(entry.readiness.eligible_now && !entry.is_referenced && entry.stimuli[0].position==2 && entry.stimuli[1].position==7);
    OK(bank_entry_prepare_edit(&entry,&edit,NULL));
    assert(edit.stimuli[0].position==1 && edit.stimuli[1].position==2);
    assert(!strcmp(edit.stimuli[0].label.data,"first") && !strcmp(edit.stimuli[1].label.data,"second"));
    updated=(BankWriteResult){0}; OK(service_bank_update_question(&services,&admin,original.question_id,&edit.input,now,&updated,NULL));
    assert(updated.question_id==original.question_id && !updated.created_version);
    OK(service_bank_get_question(&services,&admin,updated.question_id,now,&reread,NULL));
    assert(reread.stimuli[0].position==1 && reread.stimuli[1].position==2 && reread.readiness.eligible_now);
    assert(!strcmp(reread.stimuli[1].content.json.data,entry.stimuli[1].content.json.data));
    assert_question_unchanged(entry.question,reread.question);
    bank_entry_edit_free(&edit); bank_entry_detail_free(&reread); bank_entry_detail_free(&entry);
}

/**
 * @brief Helper chuyển DTO sở hữu mảng riêng; kiểm tra thứ tự nguồn, input sai, OOM và free
 *   lặp.
 */
static void test_prepare_edit_lifecycle(void)
{
    sql("INSERT INTO stimuli(entry_id,position,label,content_json) "
        "SELECT 2,1,label,content_json FROM stimuli WHERE entry_id=30 UNION ALL "
        "SELECT 2,9,'last',content_json FROM stimuli WHERE entry_id=30;");
    BankEntryDetail entry={0}; OK(service_bank_get_question(&services,&admin,2,now,&entry,NULL));
    Stimulus swap=entry.stimuli[0]; entry.stimuli[0]=entry.stimuli[1]; entry.stimuli[1]=swap;
    BankEntryEdit edit={0}; OK(bank_entry_prepare_edit(&entry,&edit,NULL));
    assert(edit.stimuli[0].content_json.data==entry.stimuli[1].content.json.data && edit.stimuli[1].content_json.data==entry.stimuli[0].content.json.data);
    assert(entry.stimuli[0].position==9 && edit.stimuli[0].position==1 && edit.stimuli[1].position==2);
    bank_entry_edit_free(&edit); bank_entry_edit_free(&edit); bank_entry_edit_free(NULL);
    for(size_t fail_at=1;fail_at<=3;++fail_at) {
        calloc_until_failure=fail_at; AppErrorCode code=bank_entry_prepare_edit(&entry,&edit,NULL);
        calloc_until_failure=0; EXPECT(code,APP_INTERNAL_ERROR);
        assert(!edit.stimuli && !edit.question && !edit.options && !edit.input.stimuli && !edit.input.question);
        assert(entry.stimuli[0].position==9 && entry.stimuli[1].position==1);
    }
    entry.stimuli[0].position=1; EXPECT(bank_entry_prepare_edit(&entry,&edit,NULL),APP_INVALID_PAYLOAD);
    entry.stimuli[0].position=0; EXPECT(bank_entry_prepare_edit(&entry,&edit,NULL),APP_INVALID_PAYLOAD);
    entry.stimuli[0].position=9; bank_entry_detail_free(&entry);
    BankEntryDetail empty={0}; EXPECT(bank_entry_prepare_edit(&empty,&edit,NULL), APP_INVALID_PAYLOAD);
    assert(!edit.input.stimulus_count); bank_entry_edit_free(&edit);
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    void (*const tests[])(void)={test_create_replace,test_drafts_and_readiness,test_validation,test_v1_extensions,test_links,test_star,
        test_permissions,test_expiry_and_nested,test_referenced_versions,test_commit_and_write_rollback,test_frame_limit,test_missing_question,test_busy,test_allocation_errors,test_nested_draft_roundtrip,test_gapped_stimuli_roundtrip,test_prepare_edit_lifecycle};
    for(size_t i=0;i<sizeof tests/sizeof *tests;++i) { setup(); tests[i](); teardown(); }
    puts("T09.2.4: single-question entries, validation, V1 extensions, DB links, admin sessions, atomic writes, versions, snapshots, nested/gapped roundtrip, edit ownership, frame limits, allocation failures and rollback OK");
    return 0;
}
