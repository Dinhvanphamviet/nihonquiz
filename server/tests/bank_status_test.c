#define _POSIX_C_SOURCE 200809L
/* T09.2.5 - Đinh Văn Phạm Việt: bật/tắt nhóm trên DB v6, bảo toàn nội dung và đề cũ. */
#include "question_bank.h"
#include "database.h"
#include "clock.h"
#include "service_context.h"
#include "exam_plan.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define EXPECT(call, expected) do { AppErrorCode got=(call); if(got!=(expected)) { \
    fprintf(stderr,"line %d: expected %d, got %d\n",__LINE__,(expected),got); } assert(got==(expected)); } while(0)
#define OK(call) EXPECT(call,APP_OK)
static ServiceContext services;
static RequestContext admin, user, anonymous;
static int64_t now;

/**
 * @brief Tính hoặc chuyển SQLite cơ sở dữ liệu dùng trong bank_status_test.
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
 * @brief Tính hoặc chuyển SQLite dùng trong bank_status_test.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 */
static void sql(const char *query) { sql_db(services.db,query); }
/**
 * @brief Tính hoặc chuyển <code>scalar</code> cơ sở dữ liệu dùng trong bank_status_test.
 * @param[in] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác này.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @return Giá trị số đã tính cho <code>scalar</code> cơ sở dữ liệu.
 */
static int64_t scalar_db(sqlite3 *db,const char *query)
{
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(db,query,-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_ROW); int64_t value=sqlite3_column_int64(stmt,0);
    sqlite3_finalize(stmt); return value;
}
/**
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong bank_status_test.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @return Giá trị số đã tính cho <code>scalar</code>.
 */
static int64_t scalar(const char *query) { return scalar_db(services.db,query); }
/**
 * @brief Tính hoặc chuyển <code>load</code> dùng trong bank_status_test.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 */
static void load(const char *path)
{
    FILE *file=fopen(path,"rb"); assert(file && !fseek(file,0,SEEK_END)); long length=ftell(file); assert(length>0); rewind(file);
    char *text=calloc((size_t)length+1,1); assert(text && fread(text,1,(size_t)length,file)==(size_t)length);
    fclose(file); sql(text); free(text);
}
/**
 * @brief Sao chép cơ sở dữ liệu.
 * @param[in] to Kết nối SQLite do bên gọi mở do bên gọi cung cấp.
 * @param[in] from Kết nối SQLite do bên gọi mở do bên gọi cung cấp.
 */
static void copy_db(sqlite3 *to,sqlite3 *from)
{
    sqlite3_backup *copy=sqlite3_backup_init(to,"main",from,"main"); assert(copy);
    assert(sqlite3_backup_step(copy,-1)==SQLITE_DONE); assert(sqlite3_backup_finish(copy)==SQLITE_OK);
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
    load("../sql/schema.sql"); load("../sql/demo.sql"); sql("UPDATE users SET role='admin' WHERE id=1");
    now=clock_unix_seconds(); OK(session_registry_create(&services.sessions,NULL));
    admin=(RequestContext){.connection={1,1},.hello_complete=true}; user=(RequestContext){.connection={2,1},.hello_complete=true};
    anonymous=(RequestContext){.connection={3,1},.hello_complete=true}; bind_user(1,&admin); bind_user(2,&user);
}
/**
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong bank_status_test.
 */
static void teardown(void)
{
    assert(sqlite3_get_autocommit(services.db) && !sqlite3_next_stmt(services.db,NULL));
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db)==SQLITE_OK);
}
/**
 * @brief Tính hoặc chuyển rỗng dùng trong bank_status_test.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 */
static void empty(const BankGroupSummary *out)
{ assert(!out->id && !out->question_count && !out->is_active && !out->is_referenced && !out->difficulty.has_value
    && !out->readiness.eligible_now && !out->readiness.jlpt_options_valid.has_value); }
/**
 * @brief Đặt đang hoạt động.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] active Giá trị đang hoạt động do bên gọi truyền vào.
 * @return Giá trị kiểu <code>BankGroupSummary</code> tương ứng với kết quả xử lý.
 */
static BankGroupSummary set_active(int64_t id,bool active)
{
    BankGroupSummary out={0}; OK(service_bank_set_group_active(&services,&admin,id,active,now,&out,NULL));
    assert(out.id==id && out.is_active==active && out.readiness.eligible_now==active && sqlite3_get_autocommit(services.db));
    return out;
}
/**
 * @brief Tính hoặc chuyển <code>reject</code> dùng trong bank_status_test.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] expected Giá trị dự kiến để so với kết quả thực tế.
 */
static void reject(int64_t id,AppErrorCode expected)
{
    BankGroupSummary out={0}; AppError error={0};
    EXPECT(service_bank_set_group_active(&services,&admin,id,true,now,&out,&error),expected);
    assert(error.code==expected && sqlite3_get_autocommit(services.db)); empty(&out);
}

/**
 * @brief Kiểm chứng <code>repository</code> bằng dữ liệu thử.
 */
static void test_repository(void)
{
    EXPECT(repo_bank_set_group_active_tx(services.db,30,false,NULL),APP_INVALID_STATE);
    OK(database_begin_immediate(services.db));
    EXPECT(repo_bank_set_group_active_tx(services.db,0,false,NULL),APP_INVALID_PAYLOAD);
    EXPECT(repo_bank_set_group_active_tx(services.db,NQ_MAX_SAFE_INTEGER+1,false,NULL),APP_INVALID_PAYLOAD);
    EXPECT(repo_bank_set_group_active_tx(services.db,999,false,NULL),APP_QUESTION_NOT_FOUND);
    assert(!sqlite3_get_autocommit(services.db));
    OK(repo_bank_set_group_active_tx(services.db,30,false,NULL));
    assert(!scalar("SELECT is_active FROM question_groups WHERE id=30"));
    assert(scalar("SELECT min(is_active) FROM questions WHERE group_id=30")==1);
    OK(repo_bank_set_group_active_tx(services.db,30,false,NULL)); OK(database_rollback(services.db));
    assert(scalar("SELECT is_active FROM question_groups WHERE id=30")==1);
    OK(database_begin_immediate(services.db)); OK(repo_bank_set_group_active_tx(services.db,30,false,NULL));
    OK(database_commit(services.db)); assert(!scalar("SELECT count(*) FROM bank_ready_groups WHERE group_id=30"));
}

/**
 * @brief Kiểm chứng bản tóm tắt <code>and</code> <code>repeat</code> bằng dữ liệu thử.
 */
static void test_summary_and_repeat(void)
{
    BankGroupSummary out=set_active(30,false);
    assert(out.question_count==2 && out.difficulty.has_value && out.difficulty.value==2 && out.is_referenced);
    assert(!out.readiness.jlpt_options_valid.has_value); set_active(30,false);
    out=set_active(30,true); assert(out.readiness.jlpt_options_valid.has_value && out.readiness.jlpt_options_valid.value);
    set_active(30,true);
    BankFilter filter={.page={100,0}}; BankGroupPage page={0}; OK(service_bank_list_groups(&services,&admin,&filter,now,&page,NULL));
    bool found=false;
    for(size_t i=0;i<page.count;++i) if(page.items[i].id==30) {
        found=true; assert(page.items[i].is_active && page.items[i].question_count==out.question_count
            && page.items[i].readiness.eligible_now && page.items[i].is_referenced==out.is_referenced);
    }
    assert(found); bank_group_page_free(&page);
    reject(0,APP_INVALID_PAYLOAD); reject(999,APP_QUESTION_NOT_FOUND);
}

/**
 * @brief Kiểm chứng <code>custom</code> <code>jlpt</code> <code>and</code>
 *   <code>difficulty</code> bằng dữ liệu thử.
 */
static void test_custom_jlpt_and_difficulty(void)
{
    /* N5 kanji chỉ còn hai lựa chọn: hợp lệ custom, không tự cấm vì khác option_count JLPT. */
    sql("DELETE FROM question_options WHERE question_id=1 AND position>2; UPDATE question_groups SET is_active=0 WHERE id=1;");
    BankGroupSummary out=set_active(1,true);
    assert(!out.difficulty.has_value && out.readiness.jlpt_options_valid.has_value && !out.readiness.jlpt_options_valid.value);
    set_active(1,false);
    /* listening_quick dùng ba number_only, reading_short dùng bốn content theo catalog. */
    set_active(32,false); out=set_active(32,true);
    assert(out.readiness.jlpt_options_valid.has_value && out.readiness.jlpt_options_valid.value && out.question_count==1);
    set_active(30,false); out=set_active(30,true); assert(out.readiness.jlpt_options_valid.value && out.question_count==2);
    /* Nhóm theo dạng có thể chưa gắn difficulty: bật không tự gán và không sửa difficulty câu. */
    sql("UPDATE question_groups SET is_active=0,difficulty=NULL WHERE id=30"); out=set_active(30,true);
    assert(!out.difficulty.has_value && scalar("SELECT difficulty FROM questions WHERE id=7")==1
        && scalar("SELECT difficulty FROM questions WHERE id=8")==3);
}

/**
 * @brief Kiểm chứng <code>draft</code> <code>and</code> <code>disabled</code> câu hỏi bằng dữ
 *   liệu thử.
 */
static void test_draft_and_disabled_question(void)
{
    sql("INSERT INTO question_groups(id,is_active) VALUES(100,0); UPDATE question_groups SET is_active=0 WHERE id=30;"
        "UPDATE questions SET is_active=0 WHERE id=8;");
    reject(100,APP_INVALID_PAYLOAD); reject(30,APP_INVALID_PAYLOAD);
    assert(!scalar("SELECT is_active FROM question_groups WHERE id=100") && !scalar("SELECT is_active FROM question_groups WHERE id=30"));
    BankGroupSummary out=set_active(100,false); assert(!out.question_count && !out.readiness.jlpt_options_valid.has_value);
    OK(service_bank_set_group_active(&services,&admin,30,false,now,&out,NULL));
    assert(!out.is_active && !out.readiness.eligible_now && !out.readiness.jlpt_options_valid.has_value);
    assert(!scalar("SELECT is_active FROM questions WHERE id=8"));
    sql("UPDATE questions SET is_active=1 WHERE id=8"); out=set_active(30,true); assert(out.question_count==2);
}

/**
 * @brief Kiểm chứng bản dữ liệu cố định <code>and</code> <code>inventory</code> bằng dữ liệu
 *   thử.
 */
static void test_snapshot_and_inventory(void)
{
    sql("CREATE TEMP TABLE prior_questions AS SELECT * FROM questions; CREATE TEMP TABLE prior_options AS SELECT * FROM question_options;"
        "CREATE TEMP TABLE prior_stimuli AS SELECT * FROM stimuli; CREATE TEMP TABLE prior_snapshots AS SELECT * FROM exam_groups;"
        "CREATE TEMP TABLE prior_history AS SELECT * FROM attempt_history; CREATE TEMP TABLE prior_attempts AS SELECT * FROM attempts;"
        "CREATE TEMP TABLE prior_answers AS SELECT * FROM answers;"
        "CREATE TEMP VIEW group_content AS SELECT id,instructions_json,transcript,difficulty FROM question_groups;"
        "CREATE TEMP TABLE prior_group_content AS SELECT * FROM group_content;");
    /* Chỉ làm biến mất khỏi kho chọn mới, không thay canonical nội dung nhóm hoặc đề đang chờ/đã đóng. */
    set_active(30,false); set_active(1,false); set_active(32,false);
    assert(!scalar("SELECT count(*) FROM bank_ready_groups WHERE group_id IN(1,30,32)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM questions EXCEPT SELECT * FROM prior_questions)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM prior_questions EXCEPT SELECT * FROM questions)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM question_options EXCEPT SELECT * FROM prior_options)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM prior_options EXCEPT SELECT * FROM question_options)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM stimuli EXCEPT SELECT * FROM prior_stimuli)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM prior_stimuli EXCEPT SELECT * FROM stimuli)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM exam_groups EXCEPT SELECT * FROM prior_snapshots)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM prior_snapshots EXCEPT SELECT * FROM exam_groups)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM attempt_history EXCEPT SELECT * FROM prior_history)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM prior_history EXCEPT SELECT * FROM attempt_history)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM attempts EXCEPT SELECT * FROM prior_attempts)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM prior_attempts EXCEPT SELECT * FROM attempts)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM answers EXCEPT SELECT * FROM prior_answers)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM prior_answers EXCEPT SELECT * FROM answers)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM group_content EXCEPT SELECT * FROM prior_group_content)"));
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM prior_group_content EXCEPT SELECT * FROM group_content)"));
    set_active(30,true); set_active(1,true); set_active(32,true);
    assert(scalar("SELECT count(*) FROM bank_ready_groups WHERE group_id IN(1,30,32)")==3);
}

/**
 * @brief Kiểm chứng <code>permissions</code> bằng dữ liệu thử.
 */
static void test_permissions(void)
{
    BankGroupSummary out={0};
    EXPECT(service_bank_set_group_active(&services,&anonymous,999,false,now,&out,NULL),APP_AUTH_REQUIRED); empty(&out);
    EXPECT(service_bank_set_group_active(&services,&user,999,false,now,&out,NULL),APP_FORBIDDEN); empty(&out);
    sql("UPDATE users SET role='user' WHERE id=1");
    EXPECT(service_bank_set_group_active(&services,&admin,30,false,now,&out,NULL),APP_FORBIDDEN);
    sql("UPDATE users SET role='admin' WHERE id=1");
    EXPECT(service_bank_set_group_active(&services,&admin,30,false,now+86400,&out,NULL),APP_INVALID_SESSION);
    RequestContext stale=admin; ++stale.connection.generation;
    EXPECT(service_bank_set_group_active(&services,&stale,30,false,now,&out,NULL),APP_INVALID_SESSION);
    sql("UPDATE user_sessions SET revoked_at=created_at WHERE user_id=1");
    EXPECT(service_bank_set_group_active(&services,&admin,30,false,now,&out,NULL),APP_INVALID_SESSION); empty(&out);
    assert(scalar("SELECT is_active FROM question_groups WHERE id=30")==1);
}

/**
 * @brief Tính hoặc chuyển <code>veto</code> chốt giao dịch dùng trong bank_status_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>veto</code> chốt giao dịch.
 */
static int veto_commit(void *unused) { (void)unused; return 1; }
/**
 * @brief Kiểm chứng <code>transaction</code> <code>failures</code> bằng dữ liệu thử.
 */
static void test_transaction_failures(void)
{
    BankGroupSummary out={0}; OK(database_begin_immediate(services.db));
    EXPECT(service_bank_set_group_active(&services,&admin,30,false,now,&out,NULL),APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db)); OK(database_rollback(services.db));
    sqlite3_commit_hook(services.db,veto_commit,NULL);
    EXPECT(service_bank_set_group_active(&services,&admin,30,false,now,&out,NULL),APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db,NULL,NULL); empty(&out);
    assert(scalar("SELECT is_active FROM question_groups WHERE id=30")==1 && sqlite3_get_autocommit(services.db));
    sql("CREATE TRIGGER reject_status BEFORE UPDATE OF is_active ON question_groups BEGIN SELECT RAISE(ABORT,'private SQL'); END;");
    AppError error={0}; EXPECT(service_bank_set_group_active(&services,&admin,30,false,now,&out,&error),APP_INTERNAL_ERROR);
    assert(error.message && !strstr(error.message,"private") && !strstr(error.message,"SQL"));
    empty(&out); assert(scalar("SELECT is_active FROM question_groups WHERE id=30")==1);
    sql("DROP TRIGGER reject_status; DROP VIEW bank_ready_groups;");
    EXPECT(service_bank_set_group_active(&services,&admin,30,false,now,&out,NULL),APP_INTERNAL_ERROR); empty(&out);
    assert(scalar("SELECT is_active FROM question_groups WHERE id=30")==1 && sqlite3_get_autocommit(services.db));
}

/**
 * @brief Kiểm chứng <code>busy</code> bằng dữ liệu thử.
 */
static void test_busy(void)
{
    char path[]="/tmp/nihonquiz-bank-status-XXXXXX"; int fd=mkstemp(path); assert(fd>=0); close(fd);
    sqlite3 *file=NULL,*other=NULL; assert(sqlite3_open(path,&file)==SQLITE_OK); copy_db(file,services.db);
    assert(sqlite3_open(path,&other)==SQLITE_OK); sql_db(file,"PRAGMA foreign_keys=ON;");
    ServiceContext target=services; target.db=file; BankGroupSummary out={0};
    sql_db(other,"BEGIN IMMEDIATE");
    EXPECT(service_bank_set_group_active(&target,&admin,30,false,now,&out,NULL),APP_SERVER_BUSY);
    empty(&out); assert(sqlite3_get_autocommit(file) && scalar_db(file,"SELECT is_active FROM question_groups WHERE id=30")==1);
    sql_db(other,"ROLLBACK; BEGIN; SELECT * FROM users;");
    /* Reader khác không cản BEGIN IMMEDIATE nhưng cản COMMIT; service phải rollback cờ đã ghi. */
    EXPECT(service_bank_set_group_active(&target,&admin,30,false,now,&out,NULL),APP_SERVER_BUSY);
    empty(&out); assert(sqlite3_get_autocommit(file) && scalar_db(file,"SELECT is_active FROM question_groups WHERE id=30")==1);
    sql_db(other,"ROLLBACK");
    OK(service_bank_set_group_active(&target,&admin,30,true,now,&out,NULL)); assert(out.is_active);
    assert(sqlite3_close(other)==SQLITE_OK && sqlite3_close(file)==SQLITE_OK); assert(!unlink(path));
}

/**
 * @brief Kiểm chứng <code>large</code> định dạng cũ nhóm câu hỏi bằng dữ liệu thử.
 */
static void test_large_legacy_group(void)
{
    /* Transcript không nằm trong frame thí sinh; vị trí stimuli v6 bị hổng vẫn được giữ nguyên. */
    sql("UPDATE question_groups SET transcript=replace(hex(zeroblob(600000)),'0','x'),is_active=0 WHERE id=30;"
        "UPDATE stimuli SET position=2 WHERE group_id=30;");
    BankGroupSummary out=set_active(30,true); assert(out.question_count==2 && out.readiness.eligible_now);
    assert(scalar("SELECT length(transcript) FROM question_groups WHERE id=30")==1200000);
    assert(scalar("SELECT position FROM stimuli WHERE group_id=30")==2); set_active(30,false);
}

/**
 * @brief Kiểm chứng <code>alternative</code> nhóm câu hỏi <code>can</code> <code>be</code>
 *   <code>selected</code>.
 */
static void assert_alternative_group_can_be_selected(void)
{
    TypeQuota quota={QUESTION_READING_SHORT,{true,2},1};
    ExamConfig config={.exam_format=FORMAT_CUSTOM,.selection_mode=SELECT_BY_TYPE,.jlpt_level=LEVEL_N3,
        .duration_seconds={true,180},.type_quotas=&quota,.type_quota_count=1};
    ExamPlan plan={0}; OK(database_begin_read(services.db));
    OK(exam_plan_build_tx(&services,&config,&plan,NULL));
    assert(plan.group_count==1 && plan.groups[0].placement.group_id==34);
    exam_plan_free(&plan); OK(database_commit(services.db));
}

/**
 * @brief Kiểm chứng công khai payload <code>limit</code> bằng dữ liệu thử.
 */
static void test_public_payload_limit(void)
{
    sql("UPDATE question_groups SET is_active=0 WHERE id=30; UPDATE question_groups SET difficulty=2 WHERE id=34;");
    assert_alternative_group_can_be_selected();
    sqlite3 *baseline=NULL; assert(sqlite3_open(":memory:",&baseline)==SQLITE_OK); copy_db(baseline,services.db);
    const char *const mutations[]={
        "UPDATE question_groups SET instructions_json=json_object('blocks',json_array(json_object('type','text','text',replace(hex(zeroblob(550000)),'0','x')))) WHERE id=30",
        "UPDATE stimuli SET content_json=json_insert(content_json,'$.blocks[#]',json_object('type','text','text',replace(hex(zeroblob(550000)),'0','x'))) WHERE group_id=30",
        "UPDATE questions SET prompt_json=json_insert(prompt_json,'$.blocks[#]',json_object('type','text','text',replace(hex(zeroblob(550000)),'0','x'))) WHERE id=7",
        "UPDATE question_options SET content_json=json_insert(content_json,'$.blocks[#]',json_object('type','text','text',replace(hex(zeroblob(550000)),'0','x'))) WHERE question_id=7 AND position=1"
    };
    for(size_t i=0;i<sizeof mutations/sizeof *mutations;++i) {
        copy_db(services.db,baseline); sql(mutations[i]);
        /* View vẫn coi nhóm là sẵn sàng: lỗi phải đến từ frame, không phải cấu trúc nội dung. */
        OK(database_begin_immediate(services.db)); OK(repo_bank_set_group_active_tx(services.db,30,true,NULL));
        assert(scalar("SELECT count(*) FROM bank_ready_groups WHERE group_id=30")==1); OK(database_rollback(services.db));
        reject(30,APP_PAYLOAD_TOO_LARGE);
        assert(!scalar("SELECT is_active FROM question_groups WHERE id=30"));
        assert_alternative_group_can_be_selected();
        /* Nhóm v6 đã bật mà quá cỡ: gọi bật lặp không tự tắt cờ cũ; vẫn tắt được bằng API. */
        sql("UPDATE question_groups SET is_active=1 WHERE id=30"); reject(30,APP_PAYLOAD_TOO_LARGE);
        assert(scalar("SELECT is_active FROM question_groups WHERE id=30")==1); set_active(30,false);
    }
    assert(sqlite3_close(baseline)==SQLITE_OK);
    /* Lỗi đọc snapshot sau UPDATE cũng phải rollback; thao tác tắt không phụ thuộc view payload. */
    sql("DROP VIEW bank_group_payloads"); reject(30,APP_INTERNAL_ERROR);
    assert(!scalar("SELECT is_active FROM question_groups WHERE id=30")); set_active(30,false);
}

/**
 * @brief Tính hoặc chuyển <code>instruction</code> đoạn chữ kích thước dùng trong
 *   bank_status_test.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 */
static void instruction_text_size(size_t length)
{
    char *text=malloc(length+1); assert(text); memset(text,'x',length); text[length]=0;
    sqlite3_stmt *stmt=NULL;
    assert(sqlite3_prepare_v2(services.db,"UPDATE question_groups SET instructions_json=json_object('blocks',json_array("
        "json_object('type','text','text',?1))) WHERE id=30",-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_bind_text(stmt,1,text,(int)length,SQLITE_STATIC)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_DONE); sqlite3_finalize(stmt); free(text);
}

/**
 * @brief Tính hoặc chuyển công khai khung bản tin <code>fits</code> dùng trong
 *   bank_status_test.
 * @return APP_OK khi hoàn thành; truyền mã lỗi từ bước kiểm tra hoặc thao tác được gọi nếu
 *   bước đó thất bại.
 */
static AppErrorCode public_frame_fits(void)
{
    sqlite3_stmt *stmt=NULL;
    assert(sqlite3_prepare_v2(services.db,"SELECT payload_json FROM bank_group_payloads WHERE group_id=30",-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_ROW);
    StringView snapshot={(const char *)sqlite3_column_text(stmt,0),(size_t)sqlite3_column_bytes(stmt,0)};
    /* Cùng ngân sách metadata tối đa V1 được quy định cho thao tác bật nhóm. */
    const Section section={NQ_MAX_SAFE_INTEGER,SECTION_KNOWLEDGE_READING,NQ_MAX_SAFE_INTEGER,NQ_MAX_SAFE_INTEGER};
    AppErrorCode code=exam_plan_group_fits(snapshot,NQ_MAX_SAFE_INTEGER,&section);
    sqlite3_finalize(stmt); return code;
}

/**
 * @brief Kiểm chứng công khai khung bản tin <code>boundary</code> bằng dữ liệu thử.
 */
static void test_public_frame_boundary(void)
{
    /* ASCII tăng một byte thì frame tăng đúng một byte; tìm biên theo helper public thật. */
    size_t low=0,high=NQ_MAX_FRAME_BYTES;
    while(low<high) {
        size_t middle=low+(high-low+1)/2; instruction_text_size(middle);
        AppErrorCode code=public_frame_fits(); assert(code==APP_OK || code==APP_PAYLOAD_TOO_LARGE);
        if(code==APP_OK) low=middle; else high=middle-1;
    }
    assert(low>NQ_MAX_FRAME_BYTES-4096 && low<NQ_MAX_FRAME_BYTES);
    instruction_text_size(low);
    /* Raw snapshot/admin detail vượt trần do transcript riêng tư vẫn không chặn frame hợp lệ. */
    sql("UPDATE question_groups SET is_active=0,transcript=replace(hex(zeroblob(600000)),'0','x') WHERE id=30");
    set_active(30,true);
    assert(scalar("SELECT length(payload_json) FROM bank_group_payloads WHERE group_id=30")>NQ_MAX_FRAME_BYTES);
    instruction_text_size(low+1); sql("UPDATE question_groups SET is_active=0 WHERE id=30");
    reject(30,APP_PAYLOAD_TOO_LARGE); assert(!scalar("SELECT is_active FROM question_groups WHERE id=30"));
    set_active(30,false);
}

/**
 * @brief Kiểm chứng điều kiện sẵn sàng <code>rules</code> bằng dữ liệu thử.
 */
static void test_readiness_rules(void)
{
    const struct { int64_t group_id; const char *mutation; } cases[]={
        {1,"UPDATE questions SET position=3 WHERE id=1"},
        {1,"UPDATE questions SET is_active=0 WHERE id=1"},
        {1,"DELETE FROM question_options WHERE question_id=1 AND position>1"},
        {1,"UPDATE question_options SET position=9 WHERE question_id=1 AND position=4"},
        {30,"UPDATE questions SET jlpt_level='N2' WHERE id=8"},
        {30,"UPDATE questions SET jlpt_level=NULL,question_type=NULL WHERE id=8"},
        {30,"UPDATE questions SET target_ref_id='missing' WHERE id=7"},
        {30,"INSERT INTO stimuli SELECT group_id,2,label,content_json FROM stimuli WHERE group_id=30"},
        {1,"UPDATE questions SET prompt_json='{\"blocks\":[7]}' WHERE id=1"},
        {1,"UPDATE questions SET prompt_json='{\"blocks\":[{\"type\":\"unknown\"}]}' WHERE id=1"},
        {1,"UPDATE questions SET prompt_json='{\"blocks\":[{\"type\":\"blank\",\"id\":\"\"}]}' WHERE id=1"},
        {1,"UPDATE questions SET prompt_json='{\"blocks\":[{\"type\":\"image\",\"asset_version_id\":\"missing\"}]}' WHERE id=1"},
        {1,"UPDATE questions SET prompt_json='{\"blocks\":[{\"type\":\"image\",\"asset_version_id\":\"demo-quick-v1\"}]}' WHERE id=1"},
        {30,"UPDATE questions SET target_ref_id=NULL WHERE id=7; DELETE FROM stimuli WHERE group_id=30"},
        {31,"UPDATE questions SET prompt_json='{\"blocks\":[{\"type\":\"star\",\"id\":\"slot_3\"}]}' WHERE id=9"},
        {31,"UPDATE questions SET target_ref_id='slot_1' WHERE id=9"},
        {31,"DELETE FROM question_options WHERE question_id=9 AND position=4"},
        {32,"DELETE FROM stimuli WHERE group_id=32"},
        {32,"UPDATE questions SET question_type='listening_utterance' WHERE id=10"},
        {30,"UPDATE questions SET jlpt_level='N2',question_type='reading_integrated',target_ref_id=NULL WHERE group_id=30"},
        {1,"PRAGMA foreign_keys=OFF; DELETE FROM question_options WHERE question_id=1 AND position=1; PRAGMA foreign_keys=ON"}
    };
    sqlite3 *baseline=NULL; assert(sqlite3_open(":memory:",&baseline)==SQLITE_OK); copy_db(baseline,services.db);
    for(size_t i=0;i<sizeof cases/sizeof *cases;++i) {
        copy_db(services.db,baseline); sql(cases[i].mutation);
        char query[128]; snprintf(query,sizeof query,"UPDATE question_groups SET is_active=0 WHERE id=%lld",(long long)cases[i].group_id); sql(query);
        BankGroupSummary out={0}; AppErrorCode code=service_bank_set_group_active(&services,&admin,cases[i].group_id,true,now,&out,NULL);
        if(code!=APP_INVALID_PAYLOAD) fprintf(stderr,"Readiness case %zu failed: %s\n",i,cases[i].mutation);
        EXPECT(code,APP_INVALID_PAYLOAD); empty(&out);
        snprintf(query,sizeof query,"SELECT is_active FROM question_groups WHERE id=%lld",(long long)cases[i].group_id);
        assert(!scalar(query) && sqlite3_get_autocommit(services.db));
    }
    assert(sqlite3_close(baseline)==SQLITE_OK);
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    void (*const tests[])(void)={test_repository,test_summary_and_repeat,test_custom_jlpt_and_difficulty,
        test_draft_and_disabled_question,test_snapshot_and_inventory,test_permissions,test_transaction_failures,
        test_busy,test_large_legacy_group,test_public_payload_limit,test_public_frame_boundary,test_readiness_rules};
    for(size_t i=0;i<sizeof tests/sizeof *tests;++i) { setup(); tests[i](); teardown(); }
    puts("T09.2.5: 12 groups, 21 readiness cases, public frame limits/boundary, private transcript, admin sessions, snapshot preservation, rollback and DB busy OK");
    return 0;
}
