#define _POSIX_C_SOURCE 200809L
#include "history.h"
#include "database.h"
#include "exam.h"
#include "clock.h"
#include "session.h"
#include "service_context.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define EXPECT(call, expected) do { AppErrorCode got=(call); if(got!=(expected)) { \
    fprintf(stderr,"line %d: expected %s, got %s (%s)\n",__LINE__,app_error_code_string(expected),app_error_code_string(got),sqlite3_errmsg(services.db)); } \
    assert(got==(expected)); } while(0)
#define OK(call) EXPECT(call,APP_OK)
static ServiceContext services;
static RequestContext owner, member, learner, anonymous;
static int64_t now;
static bool fail_page, fail_json, deny_history;
static int64_t json_remaining=-1;
static json_malloc_t json_malloc_original;
static json_free_t json_free_original;
void *__real_calloc(size_t,size_t);
/**
 * @brief Thay <code>calloc()</code> trong bài test để điều khiển hoặc quan sát lời gọi thật.
 * @param[in] count Số phần tử thực tế trong tập dữ liệu ở lượt này.
 * @param[in] size Số byte của đối tượng hoặc vùng dữ liệu được truyền vào.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
void *__wrap_calloc(size_t count,size_t size)
{
    if(fail_page && count==7 && (size==sizeof(MyExamSummary) || size==sizeof(Result))) return NULL;
    return __real_calloc(count,size);
}
/**
 * @brief Tính hoặc chuyển JSON <code>allocate</code> dùng trong history_test.
 * @param[in] size Số byte của đối tượng hoặc vùng dữ liệu được truyền vào.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
static void *json_allocate(size_t size)
{
    if(fail_json || json_remaining==0) return NULL;
    if(json_remaining>0) --json_remaining;
    return json_malloc_original(size);
}
/**
 * @brief Tính hoặc chuyển SQLite cơ sở dữ liệu dùng trong history_test.
 * @param[in,out] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác
 *   này.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 */
static void sql_db(sqlite3 *db,const char *text)
{
    char *message=NULL; int rc=sqlite3_exec(db,text,NULL,NULL,&message);
    if(rc!=SQLITE_OK) fprintf(stderr,"fixture: %s\n",message);
    sqlite3_free(message); assert(rc==SQLITE_OK);
}
/**
 * @brief Tính hoặc chuyển SQLite dùng trong history_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 */
static void sql(const char *text) { sql_db(services.db,text); }
/**
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong history_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @return Giá trị số đã tính cho <code>scalar</code>.
 */
static int64_t scalar(const char *text)
{
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,text,-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_ROW); int64_t value=sqlite3_column_int64(stmt,0); sqlite3_finalize(stmt); return value;
}
/**
 * @brief Tính hoặc chuyển <code>load</code> dùng trong history_test.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 */
static void load(const char *path)
{
    FILE *file=fopen(path,"rb"); assert(file && !fseek(file,0,SEEK_END)); long size=ftell(file); assert(size>0); rewind(file);
    char *text=calloc((size_t)size+1,1); assert(text && fread(text,1,(size_t)size,file)==(size_t)size);
    fclose(file); sql(text); free(text);
}
/**
 * @brief Tính hoặc chuyển <code>authenticate</code> dùng trong history_test.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @return Giá trị kiểu <code>RequestContext</code> tương ứng với kết quả xử lý.
 */
static RequestContext authenticate(int64_t user)
{
    RequestContext context={.connection={(uint64_t)user,(uint64_t)user},.hello_complete=true,.has_session=true};
    SessionRecord session={0}; SessionCredentials credentials={0}; SessionBindingChange change={0};
    OK(database_begin_immediate(services.db)); OK(repo_create_session_tx(services.db,user,now,&session,&credentials,NULL));
    OK(database_commit(services.db)); OK(session_bind_connection(services.sessions,&session,context.connection,&change,NULL));
    session_credentials_clear(&credentials); return context;
}
/**
 * @brief Chuẩn bị <code>setup</code> cho các ca kiểm thử gọi hàm này.
 */
static void setup(void)
{
    services=(ServiceContext){0}; assert(sqlite3_open(":memory:",&services.db)==SQLITE_OK);
    load("../build/test-schema.sql"); load("../sql/demo.sql"); now=clock_unix_seconds();
    OK(session_registry_create(&services.sessions,NULL)); owner=authenticate(1); member=authenticate(2); learner=authenticate(3);
    anonymous=(RequestContext){.connection={99,99},.hello_complete=true}; fail_page=fail_json=deny_history=false; json_remaining=-1;
}
/**
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong history_test.
 */
static void teardown(void)
{
    assert(sqlite3_get_autocommit(services.db) && !sqlite3_next_stmt(services.db,NULL));
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db)==SQLITE_OK);
}
/**
 * @brief Tính hoặc chuyển <code>exams</code> bộ lọc dùng trong history_test.
 * @param[in] limit Giá trị <code>limit</code> do bên gọi truyền vào.
 * @param[in] offset Vị trí bắt đầu đọc hoặc ghi, tính từ đầu dữ liệu liên quan.
 * @return Giá trị kiểu <code>MyExamsFilter</code> tương ứng với kết quả xử lý.
 */
static MyExamsFilter exams_filter(int64_t limit,int64_t offset) { return (MyExamsFilter){.page={limit,offset}}; }
/**
 * @brief Tính hoặc chuyển lịch sử bộ lọc dùng trong history_test.
 * @param[in] limit Giá trị <code>limit</code> do bên gọi truyền vào.
 * @param[in] offset Vị trí bắt đầu đọc hoặc ghi, tính từ đầu dữ liệu liên quan.
 * @return Giá trị kiểu <code>HistoryFilter</code> tương ứng với kết quả xử lý.
 */
static HistoryFilter history_filter(int64_t limit,int64_t offset) { return (HistoryFilter){.page={limit,offset}}; }
/**
 * @brief Tính hoặc chuyển <code>exams</code> dùng trong history_test.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @return Giá trị kiểu <code>MyExamPage</code> tương ứng với kết quả xử lý.
 */
static MyExamPage exams(const RequestContext *context,MyExamsFilter filter)
{
    MyExamPage page={0}; EventBatch events={0}; OK(service_list_my_exams(&services,context,&filter,now,&page,&events,NULL));
    assert(!events.count); event_batch_free(&events); return page;
}
/**
 * @brief Tính hoặc chuyển lịch sử dùng trong history_test.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] filter Giá trị bộ lọc do bên gọi truyền vào.
 * @return Giá trị kiểu <code>HistoryPage</code> tương ứng với kết quả xử lý.
 */
static HistoryPage history(const RequestContext *context,HistoryFilter filter)
{
    HistoryPage page={0}; EventBatch events={0}; OK(service_get_history(&services,context,&filter,now,&page,&events,NULL));
    assert(!events.count); event_batch_free(&events); return page;
}
/**
 * @brief Tìm kết quả.
 * @param[in] page Giá trị trang dữ liệu do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
static const Result *find_result(const HistoryPage *page,int64_t id)
{
    for(size_t i=0;i<page->count;++i) if(page->items[i].exam_id==id) return &page->items[i];
    assert(!"missing result"); return NULL;
}
/**
 * @brief Chuẩn bị <code>new</code> bài thi cho các ca kiểm thử gọi hàm này.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] room Giá trị phòng thi do bên gọi truyền vào.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @param[in] duration Giá trị <code>duration</code> do bên gọi truyền vào.
 * @param[in] at Giá trị <code>at</code> do bên gọi truyền vào.
 */
static void new_exam(int64_t id,bool room,int64_t user,int64_t duration,int64_t at)
{
    char query[1200];
    snprintf(query,sizeof query,"INSERT INTO exams(id,mode,owner_id,room_code,easy_count,duration_seconds,created_at) "
        "VALUES(%lld,'%s',%lld,%s,1,%lld,%lld);",(long long)id,room?"room":"practice",(long long)user,
        room?"'HISTORY'":"NULL",(long long)duration,(long long)(now-1000));
    sql(query);
    snprintf(query,sizeof query,"INSERT INTO exam_sections VALUES(%lld,1,'custom',%lld);"
        "INSERT INTO exam_snapshots SELECT %lld,1,1,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id=1;",
        (long long)id,(long long)duration,(long long)id); sql(query);
    if(room) { snprintf(query,sizeof query,"INSERT INTO attempts(exam_id,user_id,joined_at) SELECT id,2,created_at FROM exams WHERE id=%lld",(long long)id); sql(query); }
    EventBatch events={0}; OK(database_begin_immediate(services.db));
    OK(service_exam_start_tx(&services,id,at,&events,NULL)); OK(database_commit(services.db)); event_batch_free(&events);
}
/**
 * @brief Tính hoặc chuyển yêu cầu dùng trong history_test.
 * @param[in] is_history Giá trị <code>is</code> lịch sử do bên gọi truyền vào.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @return Giá trị kiểu <code>ProtocolRequest</code> tương ứng với kết quả xử lý.
 */
static ProtocolRequest request(bool is_history,const char *payload)
{
    char wire[2048]; snprintf(wire,sizeof wire,"{\"version\":1,\"type\":\"request\",\"request_id\":\"history-test\",\"action\":\"%s\",\"payload\":%s}",
        is_history?"GET_HISTORY":"LIST_MY_EXAMS",payload);
    ProtocolRequest req={0}; bool close=true; OK(protocol_parse_request((const unsigned char *)wire,strlen(wire),&req,&close,NULL)); assert(!close); return req;
}
/**
 * @brief Kiểm chứng <code>repository</code> <code>contract</code> bằng dữ liệu thử.
 */
static void test_repository_contract(void)
{
    MyExamPage my={0}; HistoryPage past={0}; MyExamsFilter mf=exams_filter(20,0); HistoryFilter hf=history_filter(20,0);
    EXPECT(repo_list_my_exams_tx(services.db,1,&mf,&my,NULL),APP_INVALID_STATE);
    EXPECT(repo_get_history_tx(services.db,1,&hf,&past,NULL),APP_INVALID_STATE);
    OK(database_begin_read(services.db));
    const Pagination invalid[]={{0,0},{101,0},{1,-1},{1,NQ_MAX_SAFE_INTEGER+1}};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;++i) {
        mf.page=hf.page=invalid[i];
        EXPECT(repo_list_my_exams_tx(services.db,1,&mf,&my,NULL),APP_INVALID_PAYLOAD);
        EXPECT(repo_get_history_tx(services.db,1,&hf,&past,NULL),APP_INVALID_PAYLOAD);
    }
    mf=exams_filter(20,0); mf.has_status=true; mf.status=(ExamStatus)99;
    hf=history_filter(20,0); hf.has_mode=true; hf.mode=(ExamMode)-1;
    EXPECT(repo_list_my_exams_tx(services.db,1,&mf,&my,NULL),APP_INVALID_PAYLOAD);
    EXPECT(repo_get_history_tx(services.db,1,&hf,&past,NULL),APP_INVALID_PAYLOAD);
    hf=history_filter(20,0); EXPECT(repo_get_history_tx(services.db,0,&hf,&past,NULL),APP_INVALID_PAYLOAD);
    OK(repo_get_history_tx(services.db,999,&hf,&past,NULL)); assert(!past.count && !past.has_more && !past.items); history_page_free(&past);
    OK(database_rollback(services.db));
}
/**
 * @brief Kiểm chứng <code>isolation</code> <code>paging</code> <code>and</code>
 *   <code>nulls</code> bằng dữ liệu thử.
 */
static void test_isolation_paging_and_nulls(void)
{
    MyExamPage my=exams(&owner,exams_filter(1,0)); assert(my.count==1 && my.has_more && my.items[0].exam_id==12); my_exam_page_free(&my);
    my=exams(&owner,exams_filter(1,1)); assert(my.items[0].exam_id==11 && my.has_more); my_exam_page_free(&my);
    my=exams(&owner,exams_filter(1,2)); assert(my.items[0].exam_id==10 && !my.has_more); my_exam_page_free(&my);
    my=exams(&owner,exams_filter(100,NQ_MAX_SAFE_INTEGER)); assert(!my.count && !my.items && !my.has_more); my_exam_page_free(&my);
    my=exams(&member,exams_filter(100,0)); assert(my.count==1 && my.items[0].exam_id==10); my_exam_page_free(&my);
    my=exams(&learner,exams_filter(100,0)); assert(my.count==2 && my.items[0].exam_id==21 && my.items[0].mode==MODE_PRACTICE
        && !my.items[0].room_code.data && !my.items[0].started_at.has_value && !my.items[0].deadline_at.has_value); my_exam_page_free(&my);
    MyExamsFilter mf=exams_filter(20,0); mf.has_status=true; mf.status=STATUS_WAITING;
    my=exams(&owner,mf); assert(my.count==2); my_exam_page_free(&my); mf.status=STATUS_RUNNING;
    my=exams(&owner,mf); assert(!my.count); my_exam_page_free(&my);
    HistoryPage past=history(&owner,history_filter(20,0)); assert(past.count==1 && past.items[0].exam_id==10 && past.items[0].user_id==1 && past.items[0].correct_count==3); history_page_free(&past);
    past=history(&member,history_filter(20,0)); assert(past.count==1 && past.items[0].user_id==2 && past.items[0].correct_count==1); history_page_free(&past);
    HistoryFilter hf=history_filter(20,0); hf.has_mode=true; hf.mode=MODE_PRACTICE;
    past=history(&owner,hf); assert(!past.count); history_page_free(&past);
    past=history(&learner,hf); assert(past.count==1 && past.items[0].exam_id==20 && !past.items[0].room_code.data); history_page_free(&past);
    my_exam_page_free(&my); history_page_free(&past); my_exam_page_free(NULL); history_page_free(NULL);
}
/**
 * @brief Kiểm chứng <code>early</code> <code>submission</code> <code>and</code> bản dữ liệu
 *   cố định lịch sử bằng dữ liệu thử.
 */
static void test_early_submission_and_snapshot_history(void)
{
    new_exam(50,true,1,300,now-10); Result result={0}; EventBatch events={0};
    sql("INSERT INTO answers VALUES(50,1,1,1)");
    OK(service_exam_submit(&services,&owner,50,now-1,&result,&events,NULL)); assert(result.correct_count==1); result_free(&result); event_batch_free(&events);
    MyExamsFilter mf=exams_filter(20,0); mf.has_status=true; mf.status=STATUS_RUNNING;
    MyExamPage my=exams(&owner,mf); assert(my.count==1 && my.items[0].exam_id==50 && my.items[0].submitted_at.has_value); my_exam_page_free(&my);
    sql("UPDATE questions SET correct_option_position=2 WHERE id=1; UPDATE bank_question_details SET is_active=0 WHERE id=1;");
    HistoryPage past=history(&owner,history_filter(20,0));
    const Result *saved=find_result(&past,50);
    assert(saved->correct_count==1 && saved->submitted_at==now-1 && saved->submit_reason==SUBMIT_MANUAL);
    history_page_free(&past); assert(scalar("SELECT closed_at IS NULL FROM exams WHERE id=50"));
}
/**
 * @brief Kiểm chứng lịch sử <code>stable</code> thứ tự bằng dữ liệu thử.
 */
static void test_history_stable_order(void)
{
    for(int64_t id=60;id<63;++id) {
        new_exam(id,false,1,300,now-10); Result result={0}; EventBatch events={0};
        OK(service_exam_submit(&services,&owner,id,now-1,&result,&events,NULL)); result_free(&result); event_batch_free(&events);
    }
    HistoryFilter hf=history_filter(1,0); hf.has_mode=true; hf.mode=MODE_PRACTICE;
    for(int64_t offset=0;offset<3;++offset) {
        hf.page.offset=offset; HistoryPage past=history(&owner,hf);
        assert(past.count==1 && past.items[0].exam_id==62-offset && past.has_more==(offset<2)); history_page_free(&past);
    }
}
/**
 * @brief Kiểm tra <code>events</code>.
 * @param[in] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần đã
 *   commit.
 */
static void check_events(const EventBatch *events)
{
    assert(events->count==4);
    for(size_t i=0;i<2;++i) assert(events->items[i].payload.type==EVENT_ATTEMPT_SUBMITTED
        && events->items[i].payload.data.attempt_submitted.submit_reason==SUBMIT_TIMEOUT
        && events->items[i].payload.data.attempt_submitted.submitted_at==now-2);
    assert(events->items[2].payload.type==EVENT_EXAM_CLOSED && events->items[3].payload.type==EVENT_ROOM_LIST_UPDATED);
}
/**
 * @brief Kiểm chứng hết thời gian chờ <code>before</code> bộ lọc <code>and</code>
 *   <code>personal</code> phạm vi bằng dữ liệu thử.
 */
static void test_timeout_before_filter_and_personal_scope(void)
{
    new_exam(50,true,1,3,now-5); new_exam(51,false,3,3,now-5);
    HistoryFilter hf=history_filter(1,NQ_MAX_SAFE_INTEGER); hf.has_mode=true; hf.mode=MODE_PRACTICE;
    HistoryPage past={0}; EventBatch events={0}; OK(service_get_history(&services,&owner,&hf,now,&past,&events,NULL));
    assert(!past.count); check_events(&events); history_page_free(&past); event_batch_free(&events);
    assert(scalar("SELECT closed_at IS NOT NULL FROM exams WHERE id=50"));
    assert(scalar("SELECT closed_at IS NULL FROM exams WHERE id=51"));
    MyExamPage my=exams(&member,exams_filter(1,0)); assert(my.items[0].exam_id==50 && my.items[0].status==STATUS_FINISHED); my_exam_page_free(&my);
    past=history(&owner,history_filter(20,0)); assert(find_result(&past,50)->submit_reason==SUBMIT_TIMEOUT); history_page_free(&past);
}
/**
 * @brief Kiểm chứng <code>authentication</code> <code>and</code> quản trị viên
 *   <code>isolation</code> bằng dữ liệu thử.
 */
static void test_authentication_and_admin_isolation(void)
{
    HistoryPage page={0}; EventBatch events={0}; HistoryFilter filter=history_filter(20,0);
    EXPECT(service_get_history(&services,&anonymous,&filter,now,&page,&events,NULL),APP_AUTH_REQUIRED);
    EXPECT(service_get_history(&services,&owner,&filter,now+NQ_SESSION_TTL_SECONDS,&page,&events,NULL),APP_INVALID_SESSION);
    sql("UPDATE users SET role='admin' WHERE id=1");
    page=history(&owner,filter); assert(page.count==1 && page.items[0].user_id==1); history_page_free(&page);
    sql("UPDATE user_sessions SET revoked_at=created_at WHERE user_id=1");
    EXPECT(service_get_history(&services,&owner,&filter,now,&page,&events,NULL),APP_INVALID_SESSION);
    assert(!page.items && !events.count && sqlite3_get_autocommit(services.db));
}
/**
 * @brief Kiểm chứng <code>envelopes</code> <code>and</code> payload <code>validation</code>
 *   bằng dữ liệu thử.
 */
static void test_envelopes_and_payload_validation(void)
{
    for(int variant=0;variant<2;++variant) {
        bool is_history=variant!=0; ProtocolRequest req=request(is_history,"{\"user_id\":999,\"extra\":\"lịch sử\"}");
        ProtocolResponse response={0}; EventBatch events={0};
        OK(is_history ? handle_get_history(&services,&owner,&req,now,&response,&events,NULL)
                      : handle_list_my_exams(&services,&owner,&req,now,&response,&events,NULL));
        protocol_request_free(&req); OwnedBytes bytes={0}; OK(protocol_response_encode(&response,&bytes,NULL));
        json_t *root=json_loadb((char *)bytes.data,bytes.length,JSON_REJECT_DUPLICATES,NULL); assert(root);
        json_t *payload=json_object_get(root,"payload"),*items=json_object_get(payload,"items");
        assert(!strcmp(json_string_value(json_object_get(root,"request_id")),"history-test")
            && !strcmp(json_string_value(json_object_get(root,"action")),is_history?"GET_HISTORY":"LIST_MY_EXAMS")
            && json_integer_value(json_object_get(payload,"limit"))==20 && json_integer_value(json_object_get(payload,"offset"))==0
            && json_array_size(items)==(is_history?1u:3u));
        assert(!json_object_get(json_array_get(items,0),"correct_option_position") && !json_object_get(json_array_get(items,0),"password_hash"));
        json_decref(root); owned_bytes_free(&bytes); protocol_response_free(&response); event_batch_free(&events);
    }
    const char *invalid[]={"{\"limit\":null}","{\"limit\":0}","{\"limit\":101}","{\"limit\":true}","{\"offset\":null}",
        "{\"offset\":-1}","{\"limit\":1.5}","{\"status\":null}","{\"status\":\"bad\"}"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;++i) {
        ProtocolRequest req={.action=ACTION_LIST_MY_EXAMS,.payload=json_loads(invalid[i],0,NULL)}; ProtocolResponse response={0}; EventBatch events={0};
        EXPECT(handle_list_my_exams(&services,&owner,&req,now,&response,&events,NULL),APP_INVALID_PAYLOAD);
        assert(!response.payload && !events.count); protocol_request_free(&req);
    }
    ProtocolRequest req={.action=ACTION_GET_HISTORY,.payload=json_pack("{s:n}","mode")}; ProtocolResponse response={0}; EventBatch events={0};
    EXPECT(handle_get_history(&services,&owner,&req,now,&response,&events,NULL),APP_INVALID_PAYLOAD); protocol_request_free(&req);
}
/**
 * @brief Đọc <code>deny</code>.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in] table Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] column Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] db Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] source Chuỗi hoặc dãy byte <code>source</code> do bên gọi cung cấp.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int deny_read(void *unused,int action,const char *table,const char *column,const char *db,const char *source)
{
    (void)unused;(void)table;(void)column;(void)db;
    return deny_history && action==SQLITE_READ && source && !strcmp(source,"attempt_history") ? SQLITE_DENY : SQLITE_OK;
}
/**
 * @brief Tính hoặc chuyển <code>fail</code> <code>reads</code> <code>after</code> chốt giao
 *   dịch dùng trong history_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>fail</code> <code>reads</code> <code>after</code> chốt
 *   giao dịch.
 */
static int fail_reads_after_commit(void *unused) { (void)unused; deny_history=true; return 0; }
/**
 * @brief Tính hoặc chuyển <code>fail</code> JSON <code>after</code> chốt giao dịch dùng trong
 *   history_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>fail</code> JSON <code>after</code> chốt giao dịch.
 */
static int fail_json_after_commit(void *unused) { (void)unused; fail_json=true; return 0; }
/**
 * @brief Kiểm chứng hết thời gian chờ <code>events</code> <code>survive</code> đọc
 *   <code>failure</code> bằng dữ liệu thử.
 */
static void test_timeout_events_survive_read_failure(void)
{
    new_exam(50,true,1,3,now-5); HistoryPage page={0}; EventBatch events={0}; HistoryFilter filter=history_filter(20,0);
    sqlite3_set_authorizer(services.db,deny_read,NULL); sqlite3_commit_hook(services.db,fail_reads_after_commit,NULL);
    EXPECT(service_get_history(&services,&owner,&filter,now,&page,&events,NULL),APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db,NULL,NULL); sqlite3_set_authorizer(services.db,NULL,NULL); deny_history=false;
    assert(!page.items && scalar("SELECT closed_at IS NOT NULL FROM exams WHERE id=50")); check_events(&events); event_batch_free(&events);
}
/**
 * @brief Kiểm chứng hết thời gian chờ <code>events</code> <code>survive</code>
 *   <code>encode</code> <code>failure</code> bằng dữ liệu thử.
 */
static void test_timeout_events_survive_encode_failure(void)
{
    new_exam(50,true,1,3,now-5); ProtocolRequest req=request(true,"{}"); ProtocolResponse response={0}; EventBatch events={0};
    json_get_alloc_funcs(&json_malloc_original,&json_free_original); json_set_alloc_funcs(json_allocate,json_free_original);
    sqlite3_commit_hook(services.db,fail_json_after_commit,NULL);
    EXPECT(handle_get_history(&services,&owner,&req,now,&response,&events,NULL),APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db,NULL,NULL); fail_json=false; json_set_alloc_funcs(json_malloc_original,json_free_original);
    assert(!response.payload && scalar("SELECT closed_at IS NOT NULL FROM exams WHERE id=50")); check_events(&events);
    protocol_request_free(&req); protocol_response_free(&response); event_batch_free(&events);
}
/**
 * @brief Kiểm chứng <code>transactions</code> <code>and</code> <code>allocation</code>
 *   <code>failure</code> bằng dữ liệu thử.
 */
static void test_transactions_and_allocation_failure(void)
{
    HistoryPage past={0}; MyExamPage my={0}; EventBatch events={0}; HistoryFilter hf=history_filter(7,0); MyExamsFilter mf=exams_filter(7,0);
    OK(database_begin_immediate(services.db)); sql("INSERT INTO topics(name) VALUES('caller transaction')");
    EXPECT(service_get_history(&services,&owner,&hf,now,&past,&events,NULL),APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db) && scalar("SELECT count(*) FROM topics WHERE name='caller transaction'")==1);
    fail_page=true;
    EXPECT(repo_get_history_tx(services.db,1,&hf,&past,NULL),APP_INTERNAL_ERROR);
    EXPECT(repo_list_my_exams_tx(services.db,1,&mf,&my,NULL),APP_INTERNAL_ERROR);
    fail_page=false; assert(!past.items && !my.items); OK(database_rollback(services.db));
}
/**
 * @brief Kiểm chứng JSON <code>allocation</code> <code>sweep</code> bằng dữ liệu thử.
 */
static void test_json_allocation_sweep(void)
{
    for(int kind=0;kind<2;++kind) {
        ProtocolRequest req=request(kind!=0,"{\"limit\":1}"); bool completed=false;
        json_get_alloc_funcs(&json_malloc_original,&json_free_original); json_set_alloc_funcs(json_allocate,json_free_original);
        for(int64_t point=0;point<512;++point) {
            ProtocolResponse response={0}; EventBatch events={0}; json_remaining=point;
            AppErrorCode code=kind ? handle_get_history(&services,&owner,&req,now,&response,&events,NULL)
                                  : handle_list_my_exams(&services,&owner,&req,now,&response,&events,NULL);
            json_remaining=-1;
            if(code==APP_OK) { completed=true; protocol_response_free(&response); break; }
            if(code!=APP_INTERNAL_ERROR) fprintf(stderr,"JSON failure kind=%d point=%lld\n",kind,(long long)point);
            EXPECT(code,APP_INTERNAL_ERROR); assert(!response.payload && !events.count && sqlite3_get_autocommit(services.db));
            protocol_response_free(&response); event_batch_free(&events);
        }
        assert(completed); json_set_alloc_funcs(json_malloc_original,json_free_original); protocol_request_free(&req);
    }
}
/**
 * @brief Tính hoặc chuyển <code>reject</code> chốt giao dịch dùng trong history_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>reject</code> chốt giao dịch.
 */
static int reject_commit(void *unused) { (void)unused; return 1; }
/**
 * @brief Kiểm chứng hết thời gian chờ chốt giao dịch <code>failure</code> <code>rolls</code>
 *   <code>back</code> <code>events</code> bằng dữ liệu thử.
 */
static void test_timeout_commit_failure_rolls_back_events(void)
{
    new_exam(50,true,1,3,now-5); HistoryPage past={0}; EventBatch events={0}; HistoryFilter filter=history_filter(20,0);
    sqlite3_commit_hook(services.db,reject_commit,NULL);
    EXPECT(service_get_history(&services,&owner,&filter,now,&past,&events,NULL),APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db,NULL,NULL);
    assert(!past.items && !events.count && sqlite3_get_autocommit(services.db));
    assert(scalar("SELECT closed_at IS NULL FROM exams WHERE id=50"));
    assert(scalar("SELECT count(*) FROM attempts WHERE exam_id=50 AND submitted_at IS NOT NULL")==0);
}
/**
 * @brief Kiểm chứng <code>busy</code> <code>without</code> <code>unnecessary</code> ghi
 *   <code>lock</code> bằng dữ liệu thử.
 */
static void test_busy_without_unnecessary_write_lock(void)
{
    char path[]="/tmp/nihonquiz-history-XXXXXX"; int fd=mkstemp(path); assert(fd>=0); close(fd);
    sqlite3 *original=services.db,*file=NULL,*other=NULL; assert(sqlite3_open(path,&file)==SQLITE_OK);
    sqlite3_backup *copy=sqlite3_backup_init(file,"main",original,"main"); assert(copy && sqlite3_backup_step(copy,-1)==SQLITE_DONE); assert(sqlite3_backup_finish(copy)==SQLITE_OK);
    services.db=file; assert(sqlite3_open(path,&other)==SQLITE_OK); sql_db(file,"PRAGMA foreign_keys=ON"); sql_db(other,"BEGIN IMMEDIATE");
    HistoryPage past=history(&owner,history_filter(20,0)); history_page_free(&past); sql_db(other,"ROLLBACK");
    new_exam(50,true,1,3,now-5); sql_db(other,"BEGIN IMMEDIATE"); EventBatch events={0}; HistoryFilter filter=history_filter(20,0);
    EXPECT(service_get_history(&services,&owner,&filter,now,&past,&events,NULL),APP_SERVER_BUSY);
    assert(sqlite3_get_autocommit(file) && !past.items && !events.count); sql_db(other,"ROLLBACK");
    OK(service_get_history(&services,&owner,&filter,now,&past,&events,NULL)); check_events(&events); history_page_free(&past); event_batch_free(&events);
    assert(!sqlite3_close(other) && !sqlite3_close(file)); services.db=original; assert(!unlink(path));
}
/**
 * @brief Kiểm chứng <code>full</code> <code>envelope</code> khung bản tin <code>limit</code>
 *   bằng dữ liệu thử.
 */
static void test_full_envelope_frame_limit(void)
{
    char *code=malloc(NQ_MAX_FRAME_BYTES+1); assert(code); memset(code,'x',NQ_MAX_FRAME_BYTES); code[NQ_MAX_FRAME_BYTES]=0;
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,"INSERT INTO exams(id,mode,owner_id,room_code,easy_count,duration_seconds) VALUES(?1,'room',1,?2,1,60)",-1,&stmt,NULL)==SQLITE_OK);
    for(int pass=0;pass<2;++pass) {
        sqlite3_bind_int(stmt,1,99+pass); sqlite3_bind_text(stmt,2,code,pass?NQ_MAX_FRAME_BYTES-1024:NQ_MAX_FRAME_BYTES,SQLITE_STATIC);
        assert(sqlite3_step(stmt)==SQLITE_DONE); sqlite3_reset(stmt);
        ProtocolRequest req=request(false,"{\"limit\":1,\"offset\":0}"); ProtocolResponse response={0}; EventBatch events={0};
        EXPECT(handle_list_my_exams(&services,&owner,&req,now,&response,&events,NULL),pass?APP_OK:APP_PAYLOAD_TOO_LARGE);
        assert(!events.count); if(!pass) assert(!response.payload);
        protocol_request_free(&req); protocol_response_free(&response);
    }
    sqlite3_finalize(stmt); free(code);
}
/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    void (*tests[])(void)={test_repository_contract,test_isolation_paging_and_nulls,test_early_submission_and_snapshot_history,
        test_history_stable_order,test_timeout_before_filter_and_personal_scope,test_authentication_and_admin_isolation,
        test_envelopes_and_payload_validation,test_timeout_events_survive_read_failure,test_timeout_events_survive_encode_failure,
        test_transactions_and_allocation_failure,test_json_allocation_sweep,test_timeout_commit_failure_rolls_back_events,
        test_busy_without_unnecessary_write_lock,test_full_envelope_frame_limit};
    for(size_t i=0;i<sizeof tests/sizeof *tests;++i) { setup(); tests[i](); teardown(); }
    puts("T15.1: 14 groups: personal isolation, paging/nulls/order, early submit/snapshot, timeout commit/rollback, parser/encoder, allocation/busy/frame limits OK");
    return 0;
}
