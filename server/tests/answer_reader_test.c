#define _POSIX_C_SOURCE 200809L
/* T10 - Đinh Văn Phạm Việt: đọc lựa chọn cá nhân, snapshot/revision và handler trên DB v6. */
#include "answer_reader.h"
#include "database.h"
#include "exam.h"
#include "clock.h"
#include "protocol.h"
#include "service_context.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define EXPECT(call, expected) do { AppErrorCode got=(call); if(got!=(expected)) { \
    fprintf(stderr,"line %d: expected %s got %s\n",__LINE__,app_error_code_string(expected),app_error_code_string(got)); } \
    assert(got==(expected)); } while(0)
#define OK(call) EXPECT(call,APP_OK)
static ServiceContext services;
static RequestContext owner, member, learner, anonymous;
static int64_t now;
static bool fail_page_allocation, fail_json_allocation, deny_answers;
static int64_t json_failure_after = -1;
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
    if(fail_page_allocation && count==3 && size==sizeof(SavedAnswer)) return NULL;
    return __real_calloc(count,size);
}
/**
 * @brief Tính hoặc chuyển JSON <code>allocate</code> dùng trong answer_reader_test.
 * @param[in] size Số byte của đối tượng hoặc vùng dữ liệu được truyền vào.
 * @return Con trỏ tới dữ liệu tìm được hoặc dựng được; NULL khi không có kết quả hợp lệ.
 */
static void *json_allocate(size_t size)
{
    if(fail_json_allocation || json_failure_after==0) return NULL;
    if(json_failure_after>0) --json_failure_after;
    return json_malloc_original(size);
}
/**
 * @brief Tính hoặc chuyển SQLite cơ sở dữ liệu dùng trong answer_reader_test.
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
 * @brief Tính hoặc chuyển SQLite dùng trong answer_reader_test.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 */
static void sql(const char *query) { sql_db(services.db,query); }
/**
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong answer_reader_test.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 * @return Giá trị số đã tính cho <code>scalar</code>.
 */
static int64_t scalar(const char *query)
{
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,query,-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_ROW); int64_t result=sqlite3_column_int64(stmt,0);
    sqlite3_finalize(stmt); return result;
}
/**
 * @brief Tính hoặc chuyển <code>load</code> dùng trong answer_reader_test.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 */
static void load(const char *path)
{
    FILE *file=fopen(path,"rb"); assert(file && !fseek(file,0,SEEK_END)); long size=ftell(file); assert(size>0); rewind(file);
    char *text=calloc((size_t)size+1,1); assert(text && fread(text,1,(size_t)size,file)==(size_t)size);
    fclose(file); sql(text); free(text);
}
/**
 * @brief Tính hoặc chuyển <code>authenticate</code> dùng trong answer_reader_test.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return Giá trị kiểu <code>RequestContext</code> tương ứng với kết quả xử lý.
 */
static RequestContext authenticate(int64_t id)
{
    RequestContext context={.connection={(uint64_t)id,(uint64_t)id},.hello_complete=true,.has_session=true};
    SessionRecord session={0}; SessionCredentials credentials={0}; SessionBindingChange change={0};
    OK(database_begin_immediate(services.db)); OK(repo_create_session_tx(services.db,id,now,&session,&credentials,NULL));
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
    OK(session_registry_create(&services.sessions,NULL));
    owner=authenticate(1); member=authenticate(2); learner=authenticate(3);
    anonymous=(RequestContext){.connection={9,9},.hello_complete=true};
    fail_page_allocation=fail_json_allocation=deny_answers=false;
    json_failure_after=-1;
}
/**
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong answer_reader_test.
 */
static void teardown(void)
{
    assert(sqlite3_get_autocommit(services.db) && !sqlite3_next_stmt(services.db,NULL));
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db)==SQLITE_OK);
}
/**
 * @brief Tính hoặc chuyển rỗng dùng trong answer_reader_test.
 * @param[in] page Trang đáp án đã lưu và mốc đọc tiếp do bên gọi cung cấp.
 */
static void empty(const AnswerPage *page)
{ assert(!page->exam_id && !page->items && !page->count && !page->answer_count && !page->answers_revision && !page->next_after_position.has_value); }
/**
 * @brief Tính hoặc chuyển phiên bản đáp án dùng trong answer_reader_test.
 * @param[in] exam Giá trị bài thi do bên gọi truyền vào.
 * @param[in] user Giá trị người dùng do bên gọi truyền vào.
 * @return Giá trị số đã tính cho phiên bản đáp án.
 */
static int64_t revision(int64_t exam,int64_t user)
{
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,
        "SELECT answers_revision FROM attempts WHERE exam_id=?1 AND user_id=?2",-1,&stmt,NULL)==SQLITE_OK);
    sqlite3_bind_int64(stmt,1,exam); sqlite3_bind_int64(stmt,2,user); assert(sqlite3_step(stmt)==SQLITE_ROW);
    int64_t result=sqlite3_column_int64(stmt,0); sqlite3_finalize(stmt); return result;
}
/**
 * @brief Tính hoặc chuyển <code>start</code> dùng trong answer_reader_test.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in] at Giá trị <code>at</code> do bên gọi truyền vào.
 */
static void start(int64_t id,int64_t at)
{
    EventBatch events={0}; OK(database_begin_immediate(services.db));
    AppErrorCode code=service_exam_start_tx(&services,id,at,&events,NULL);
    if(code!=APP_OK) fprintf(stderr,"Fixture start %lld: %s\n",(long long)id,sqlite3_errmsg(services.db));
    OK(code); OK(database_commit(services.db)); event_batch_free(&events);
}
/**
 * @brief Tính hoặc chuyển <code>sparse</code> dùng trong answer_reader_test.
 */
static void sparse(void)
{
    start(21,now);
    sql("INSERT INTO answers(exam_id,user_id,position,selected_option_position) "
        "SELECT 21,3,position,correct_option_position FROM exam_questions WHERE exam_id=21 AND position IN(1,3,5)");
    assert(revision(21,3)==3);
}
/**
 * @brief Tính hoặc chuyển <code>get</code> dùng trong answer_reader_test.
 * @param[in] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền khi
 *   cần.
 * @param[in] input ID bài, cursor và phiên bản đáp án cần đọc do bên gọi cung cấp.
 * @return Giá trị kiểu <code>AnswerPage</code> tương ứng với kết quả xử lý.
 */
static AnswerPage get(const RequestContext *context,AnswerPageInput input)
{
    AnswerPage out={0}; EventBatch events={0}; OK(service_get_exam_answers(&services,context,&input,now,&out,&events,NULL));
    assert(sqlite3_get_autocommit(services.db) && !events.count); event_batch_free(&events); return out;
}
/**
 * @brief Tính hoặc chuyển yêu cầu dùng trong answer_reader_test.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @return Giá trị kiểu <code>ProtocolRequest</code> tương ứng với kết quả xử lý.
 */
static ProtocolRequest request(json_t *payload)
{
    ProtocolRequest result={.version=1,.action=ACTION_GET_EXAM_ANSWERS,.payload=payload};
    strcpy(result.request_id,"answer-test"); strcpy(result.action_name,"GET_EXAM_ANSWERS"); return result;
}
/**
 * @brief Kiểm chứng đã thay đổi dữ liệu trao đổi trên mạng.
 * @param[in,out] req Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi cung
 *   cấp; hàm cập nhật phần trạng thái liên quan.
 * @param[out] error Ô nhận mã và chi tiết lỗi; các lời gọi không cần chi tiết có thể truyền
 *   NULL.
 * @param[in] expected Giá trị dự kiến để so với kết quả thực tế.
 */
static void assert_changed_wire(ProtocolRequest *req,AppError *error,int64_t expected)
{
    ProtocolResponse response={0}; OwnedBytes bytes={0};
    assert(error->code==APP_ANSWERS_CHANGED && error->has_answers_revision && error->answers_revision==expected);
    OK(protocol_build_error(req,error,now,&response,NULL)); OK(protocol_response_encode(&response,&bytes,NULL));
    json_t *root=json_loadb((char *)bytes.data,bytes.length,0,NULL); assert(root);
    json_t *details=json_object_get(json_object_get(root,"error"),"details");
    assert(json_integer_value(json_object_get(details,"answers_revision"))==expected && !json_object_get(root,"payload"));
    json_decref(root); owned_bytes_free(&bytes); protocol_response_free(&response);
}

/**
 * @brief Kiểm chứng <code>repository</code> <code>contract</code> bằng dữ liệu thử.
 */
static void test_repository_contract(void)
{
    AnswerPage out={0}; AnswerPageInput input={21,0,0,100};
    EXPECT(repo_get_exam_answers_tx(services.db,3,&input,&out,NULL),APP_INVALID_STATE);
    OK(database_begin_read(services.db));
    EXPECT(repo_get_exam_answers_tx(services.db,0,&input,&out,NULL),APP_INVALID_PAYLOAD);
    const AnswerPageInput invalid[]={ {0,0,0,100},{21,-1,0,100},{21,0,-1,100},{21,0,0,0},{21,0,0,101},
        {NQ_MAX_SAFE_INTEGER+1,0,0,100},{21,NQ_MAX_SAFE_INTEGER+1,0,100},{21,0,NQ_MAX_SAFE_INTEGER+1,100} };
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;++i) EXPECT(repo_get_exam_answers_tx(services.db,3,&invalid[i],&out,NULL),APP_INVALID_PAYLOAD);
    input.exam_id=999; EXPECT(repo_get_exam_answers_tx(services.db,3,&input,&out,NULL),APP_EXAM_NOT_FOUND);
    input.exam_id=21; EXPECT(repo_get_exam_answers_tx(services.db,1,&input,&out,NULL),APP_FORBIDDEN); empty(&out);
    OK(repo_get_exam_answers_tx(services.db,3,&input,&out,NULL)); assert(!out.count && out.exam_id==21 && !out.next_after_position.has_value);
    answer_page_free(&out); assert(!sqlite3_get_autocommit(services.db)); OK(database_rollback(services.db));
}

/**
 * @brief Kiểm chứng <code>sparse</code> <code>paging</code> <code>and</code>
 *   <code>closed</code> bằng dữ liệu thử.
 */
static void test_sparse_paging_and_closed(void)
{
    sparse(); AnswerPageInput input={21,3,0,2}; AnswerPage out=get(&learner,input);
    assert(out.answer_count==3 && out.count==2 && out.items[0].position==1 && out.items[1].position==3
        && out.next_after_position.has_value && out.next_after_position.value==3);
    input.after_position=out.next_after_position.value; answer_page_free(&out);
    out=get(&learner,input); assert(out.count==1 && out.items[0].position==5 && !out.next_after_position.has_value); answer_page_free(&out);
    input.after_position=NQ_MAX_SAFE_INTEGER; out=get(&learner,input); assert(out.answer_count==3 && !out.count); answer_page_free(&out);
    input.after_position=0; input.limit=3; out=get(&learner,input); assert(out.count==3 && !out.next_after_position.has_value); answer_page_free(&out);
    out=get(&owner,(AnswerPageInput){10,revision(10,1),0,100}); assert(out.answer_count==3 && out.count==3); answer_page_free(&out);
    out=get(&member,(AnswerPageInput){10,revision(10,2),0,100}); assert(out.answer_count==1 && out.count==1); answer_page_free(&out);
    out=get(&learner,(AnswerPageInput){20,revision(20,3),0,100}); assert(out.answer_count==1 && out.count==1); answer_page_free(&out);
}

/**
 * @brief Kiểm chứng đã thay đổi phiên bản đáp án bằng dữ liệu thử.
 */
static void test_changed_revision(void)
{
    sparse(); AnswerPageInput input={21,3,0,1}; AnswerPage out=get(&learner,input); answer_page_free(&out);
    AnswerMutation mutation={0}; EventBatch events={0};
    int64_t current=scalar("SELECT selected_option_position FROM answers WHERE exam_id=21 AND user_id=3 AND position=1");
    OK(service_exam_update_answer(&services,&learner,&(AnswerUpdateInput){21,1,current==1?2:1},now,&mutation,&events,NULL));
    assert(mutation.answers_revision==4); event_batch_free(&events); input.after_position=1;
    AppError error={0}; EXPECT(service_get_exam_answers(&services,&learner,&input,now,&out,&events,&error),APP_ANSWERS_CHANGED); empty(&out);
    ProtocolRequest req=request(json_object()); assert_changed_wire(&req,&error,4); protocol_request_free(&req);
    input.answers_revision=4; out=get(&learner,input); assert(out.count==1 && out.items[0].position==3); answer_page_free(&out);
    OK(service_exam_clear_answer(&services,&learner,&(AnswerClearInput){21,3},now,&mutation,&events,NULL));
    assert(mutation.answers_revision==5); event_batch_free(&events);
    EXPECT(service_get_exam_answers(&services,&learner,&input,now,&out,&events,&error),APP_ANSWERS_CHANGED);
    assert(error.answers_revision==5 && error.has_answers_revision); empty(&out);
    OK(service_exam_clear_answer(&services,&learner,&(AnswerClearInput){21,3},now,&mutation,&events,NULL));
    assert(mutation.answers_revision==5 && !events.count);
    input.answers_revision=5; input.after_position=0; input.limit=100;
    out=get(&learner,input); assert(out.answer_count==2 && out.count==2 && out.items[1].position==5); answer_page_free(&out);
}

/**
 * @brief Kiểm chứng <code>permissions</code> bằng dữ liệu thử.
 */
static void test_permissions(void)
{
    AnswerPageInput input={21,0,0,100}; AnswerPage out={0}; EventBatch events={0};
    EXPECT(service_get_exam_answers(&services,&anonymous,&input,now,&out,&events,NULL),APP_AUTH_REQUIRED);
    EXPECT(service_get_exam_answers(&services,&member,&input,now,&out,&events,NULL),APP_FORBIDDEN);
    sql("UPDATE users SET role='admin' WHERE id=1");
    EXPECT(service_get_exam_answers(&services,&owner,&input,now,&out,&events,NULL),APP_FORBIDDEN);
    RequestContext spoof=member; spoof.user_id=3; spoof.session_id=3;
    EXPECT(service_get_exam_answers(&services,&spoof,&input,now,&out,&events,NULL),APP_FORBIDDEN);
    spoof=learner; ++spoof.connection.generation;
    EXPECT(service_get_exam_answers(&services,&spoof,&input,now,&out,&events,NULL),APP_INVALID_SESSION);
    spoof=learner; spoof.hello_complete=false;
    EXPECT(service_get_exam_answers(&services,&spoof,&input,now,&out,&events,NULL),APP_HANDSHAKE_REQUIRED);
    input.exam_id=999; EXPECT(service_get_exam_answers(&services,&learner,&input,now,&out,&events,NULL),APP_EXAM_NOT_FOUND);
    input.exam_id=21; EXPECT(service_get_exam_answers(&services,&learner,&input,now+86400,&out,&events,NULL),APP_INVALID_SESSION);
    sql("UPDATE user_sessions SET revoked_at=created_at WHERE user_id=3");
    EXPECT(service_get_exam_answers(&services,&learner,&input,now,&out,&events,NULL),APP_INVALID_SESSION); empty(&out); assert(!events.count);
}

/**
 * @brief Kiểm chứng <code>handler</code> <code>validation</code> <code>and</code> dữ liệu
 *   trao đổi trên mạng bằng dữ liệu thử.
 */
static void test_handler_validation_and_wire(void)
{
    sparse(); ProtocolRequest req=request(json_pack("{s:i,s:i,s:i}","exam_id",21,"answers_revision",3,"user_id",1));
    ProtocolResponse response={0}; EventBatch events={0}; AppError error={0};
    OK(handle_get_exam_answers(&services,&learner,&req,now,&response,&events,&error));
    json_t *items=json_object_get(response.payload,"items"); assert(json_array_size(items)==3);
    assert(json_object_size(response.payload)==5 && json_object_size(json_array_get(items,0))==2
        && json_is_null(json_object_get(response.payload,"next_after_position")));
    OwnedBytes encoded={0}; OK(protocol_response_encode(&response,&encoded,NULL)); assert(encoded.length<1048576);
    assert(!strstr((char *)response.action_name,"USER"));
    owned_bytes_free(&encoded); protocol_response_free(&response); protocol_request_free(&req);
    const char *const invalid[]={"{}","{\"exam_id\":21,\"answers_revision\":null}",
        "{\"exam_id\":21,\"answers_revision\":3,\"limit\":null}","{\"exam_id\":21,\"answers_revision\":3,\"limit\":0}",
        "{\"exam_id\":21,\"answers_revision\":3,\"limit\":101}","{\"exam_id\":21,\"answers_revision\":3,\"after_position\":-1}",
        "{\"exam_id\":21,\"answers_revision\":3,\"after_position\":null}","{\"exam_id\":21,\"answers_revision\":3.0}",
        "{\"exam_id\":21,\"answers_revision\":3,\"limit\":true}"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;++i) {
        req=request(json_loads(invalid[i],0,NULL)); assert(req.payload);
        EXPECT(handle_get_exam_answers(&services,&learner,&req,now,&response,&events,&error),APP_INVALID_PAYLOAD);
        assert(!response.payload && !events.count); protocol_request_free(&req);
    }
    req=request(json_pack("{s:i,s:i}","exam_id",21,"answers_revision",2));
    EXPECT(handle_get_exam_answers(&services,&learner,&req,now,&response,&events,&error),APP_ANSWERS_CHANGED);
    assert_changed_wire(&req,&error,3); protocol_request_free(&req);
}

/**
 * @brief Kiểm chứng JSON <code>envelope</code> <code>pipeline</code> bằng dữ liệu thử.
 */
static void test_json_envelope_pipeline(void)
{
    sparse();
    const struct {
        const char *id, *wire;
        AppErrorCode expected;
        size_t count;
        int64_t first_position, next_position;
    } cases[]={
        {"env-first", "{\"version\":1,\"type\":\"request\",\"request_id\":\"env-first\","
            "\"action\":\"GET_EXAM_ANSWERS\",\"payload\":{\"exam_id\":21,\"answers_revision\":3,\"after_position\":0,\"limit\":2}}",
            APP_OK,2,1,3},
        {"env-default", "{\"version\":1,\"type\":\"request\",\"request_id\":\"env-default\","
            "\"action\":\"GET_EXAM_ANSWERS\",\"extension\":true,"
            "\"payload\":{\"exam_id\":21,\"answers_revision\":3,\"user_id\":1,\"extension\":{\"label\":\"phục hồi\"}}}",
            APP_OK,3,1,0},
        {"env-last", "{\"version\":1,\"type\":\"request\",\"request_id\":\"env-last\","
            "\"action\":\"GET_EXAM_ANSWERS\",\"payload\":{\"exam_id\":21,\"answers_revision\":3,\"after_position\":3,\"limit\":2}}",
            APP_OK,1,5,0},
        {"env-stale", "{\"version\":1,\"type\":\"request\",\"request_id\":\"env-stale\","
            "\"action\":\"GET_EXAM_ANSWERS\",\"payload\":{\"exam_id\":21,\"answers_revision\":2}}",
            APP_ANSWERS_CHANGED,0,0,0}
    };
    for(size_t i=0;i<sizeof cases/sizeof *cases;++i) {
        ProtocolRequest req={0}; ProtocolResponse response={0}; EventBatch events={0}; AppError error={0};
        bool must_close=true;
        OK(protocol_parse_request((const unsigned char *)cases[i].wire,strlen(cases[i].wire),&req,&must_close,&error));
        assert(!must_close && req.version==1 && req.action==ACTION_GET_EXAM_ANSWERS && !strcmp(req.request_id,cases[i].id));
        EXPECT(handle_get_exam_answers(&services,&learner,&req,now,&response,&events,&error),cases[i].expected);
        if(cases[i].expected!=APP_OK) {
            assert(!response.payload && error.has_answers_revision && error.answers_revision==3);
            /* Cùng error builder mà tầng net sẽ gọi; chưa đi qua router hoặc socket. */
            OK(protocol_build_error(&req,&error,now,&response,NULL));
        }
        /* Response sở hữu dữ liệu độc lập: hủy request đã parse trước khi encode. */
        protocol_request_free(&req);
        OwnedBytes bytes={0}; OK(protocol_response_encode(&response,&bytes,NULL));
        assert(bytes.length<NQ_MAX_FRAME_BYTES && !events.count && sqlite3_get_autocommit(services.db));
        json_t *root=json_loadb((const char *)bytes.data,bytes.length,JSON_REJECT_DUPLICATES,NULL); assert(root);
        assert(json_integer_value(json_object_get(root,"version"))==1
            && !strcmp(json_string_value(json_object_get(root,"type")),"response")
            && !strcmp(json_string_value(json_object_get(root,"request_id")),cases[i].id)
            && !strcmp(json_string_value(json_object_get(root,"action")),"GET_EXAM_ANSWERS")
            && json_integer_value(json_object_get(root,"server_time"))==now);
        if(cases[i].expected==APP_OK) {
            json_t *payload=json_object_get(root,"payload"), *items=json_object_get(payload,"items");
            assert(json_is_true(json_object_get(root,"ok")) && !json_object_get(root,"error")
                && json_integer_value(json_object_get(payload,"exam_id"))==21
                && json_integer_value(json_object_get(payload,"answers_revision"))==3
                && json_integer_value(json_object_get(payload,"answer_count"))==3
                && json_array_size(items)==cases[i].count
                && json_integer_value(json_object_get(json_array_get(items,0),"position"))==cases[i].first_position);
            json_t *next=json_object_get(payload,"next_after_position");
            assert(cases[i].next_position ? json_is_integer(next) && json_integer_value(next)==cases[i].next_position : json_is_null(next));
        } else {
            json_t *failure=json_object_get(root,"error"), *details=json_object_get(failure,"details");
            assert(json_is_false(json_object_get(root,"ok")) && !json_object_get(root,"payload")
                && !strcmp(json_string_value(json_object_get(failure,"code")),"ANSWERS_CHANGED")
                && json_is_integer(json_object_get(details,"answers_revision"))
                && json_integer_value(json_object_get(details,"answers_revision"))==3);
        }
        json_decref(root); owned_bytes_free(&bytes); protocol_response_free(&response); event_batch_free(&events);
    }
}

/**
 * @brief Tính hoặc chuyển đã hết hạn phòng thi dùng trong answer_reader_test.
 */
static void expired_room(void)
{
    sql("INSERT INTO exams(id,mode,owner_id,room_code,easy_count,duration_seconds,created_at) "
        "VALUES(50,'room',1,'READER',1,3,unixepoch()-20);"
        "INSERT INTO attempts(exam_id,user_id,joined_at) SELECT 50,2,created_at FROM exams WHERE id=50;"
        "INSERT INTO exam_sections VALUES(50,1,'custom',3);"
        "INSERT INTO exam_snapshots SELECT 50,1,1,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id=1;");
    start(50,now-5);
}
/**
 * @brief Kiểm tra hết thời gian chờ <code>events</code>.
 * @param[in] events Lô sự kiện phía gọi giữ. Hàm có thể nối thêm sự kiện; chỉ phát phần đã
 *   commit.
 */
static void check_timeout_events(const EventBatch *events)
{
    assert(events->count==4);
    for(size_t i=0;i<2;++i) {
        assert(events->items[i].payload.type==EVENT_ATTEMPT_SUBMITTED);
        const Result *result=&events->items[i].payload.data.attempt_submitted;
        assert(result->submit_reason==SUBMIT_TIMEOUT && result->submitted_at==now-2);
    }
    assert(events->items[2].payload.type==EVENT_EXAM_CLOSED && events->items[3].payload.type==EVENT_ROOM_LIST_UPDATED);
}
/**
 * @brief Kiểm chứng hết thời gian chờ <code>and</code> <code>stale</code> bằng dữ liệu thử.
 */
static void test_timeout_and_stale(void)
{
    expired_room(); AnswerPage out={0}; EventBatch events={0}; AppError error={0};
    AnswerPageInput input={50,1,0,100};
    EXPECT(service_get_exam_answers(&services,&learner,&input,now,&out,&events,NULL),APP_FORBIDDEN);
    assert(!scalar("SELECT closed_at IS NOT NULL FROM exams WHERE id=50") && !events.count);
    EXPECT(service_get_exam_answers(&services,&owner,&input,now,&out,&events,&error),APP_ANSWERS_CHANGED);
    assert(error.has_answers_revision && error.answers_revision==0); empty(&out); check_timeout_events(&events);
    assert(scalar("SELECT closed_at FROM exams WHERE id=50")==now); event_batch_free(&events);
    input.answers_revision=0; out=get(&owner,input); assert(!out.answer_count && !out.count); answer_page_free(&out);
}

/**
 * @brief Tính hoặc chuyển <code>veto</code> chốt giao dịch dùng trong answer_reader_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>veto</code> chốt giao dịch.
 */
static int veto_commit(void *unused) { (void)unused; return 1; }
/**
 * @brief Đọc <code>enable</code> <code>failure</code>.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>enable</code> đọc <code>failure</code>.
 */
static int enable_read_failure(void *unused) { (void)unused; deny_answers=true; return 0; }
/**
 * @brief Tính hoặc chuyển <code>authorizer</code> dùng trong answer_reader_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in] table Chuỗi hoặc dãy byte <code>table</code> do bên gọi cung cấp.
 * @param[in] column Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] db Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] source Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int authorizer(void *unused,int action,const char *table,const char *column,const char *db,const char *source)
{
    (void)unused; (void)column; (void)db; (void)source;
    return deny_answers && action==SQLITE_READ && table && !strcmp(table,"answers") ? SQLITE_DENY : SQLITE_OK;
}
/**
 * @brief Kiểm chứng hết thời gian chờ <code>failure</code> <code>and</code>
 *   <code>committed</code> <code>events</code> bằng dữ liệu thử.
 */
static void test_timeout_failure_and_committed_events(void)
{
    expired_room(); AnswerPage out={0}; EventBatch events={0}; AnswerPageInput input={50,0,0,100};
    sqlite3_commit_hook(services.db,veto_commit,NULL);
    EXPECT(service_get_exam_answers(&services,&owner,&input,now,&out,&events,NULL),APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db,NULL,NULL);
    empty(&out); assert(!events.count && !scalar("SELECT closed_at IS NOT NULL FROM exams WHERE id=50"));
    sqlite3_set_authorizer(services.db,authorizer,NULL); sqlite3_commit_hook(services.db,enable_read_failure,NULL);
    EXPECT(service_get_exam_answers(&services,&owner,&input,now,&out,&events,NULL),APP_INTERNAL_ERROR);
    sqlite3_commit_hook(services.db,NULL,NULL); sqlite3_set_authorizer(services.db,NULL,NULL); deny_answers=false;
    empty(&out); check_timeout_events(&events); assert(scalar("SELECT closed_at FROM exams WHERE id=50")==now);
    event_batch_free(&events); out=get(&owner,input); answer_page_free(&out);
}

/**
 * @brief Kiểm chứng <code>transaction</code> <code>and</code> <code>allocations</code> bằng
 *   dữ liệu thử.
 */
static void test_transaction_and_allocations(void)
{
    sparse(); AnswerPageInput input={21,3,0,3}; AnswerPage out={0}; EventBatch events={0}; AppError error={0};
    OK(database_begin_immediate(services.db));
    EXPECT(service_get_exam_answers(&services,&learner,&input,now,&out,&events,&error),APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db)); OK(database_rollback(services.db));
    fail_page_allocation=true;
    EXPECT(service_get_exam_answers(&services,&learner,&input,now,&out,&events,&error),APP_INTERNAL_ERROR);
    fail_page_allocation=false; empty(&out); assert(!events.count && revision(21,3)==3);
    ProtocolRequest req=request(json_pack("{s:i,s:i}","exam_id",21,"answers_revision",3)); ProtocolResponse response={0};
    json_get_alloc_funcs(&json_malloc_original,&json_free_original); json_set_alloc_funcs(json_allocate,json_free_original);
    bool completed=false;
    for(int64_t failure_point=0;failure_point<256;++failure_point) {
        json_failure_after=failure_point;
        AppErrorCode code=handle_get_exam_answers(&services,&learner,&req,now,&response,&events,&error);
        json_failure_after=-1;
        if(code==APP_OK) { completed=true; protocol_response_free(&response); break; }
        EXPECT(code,APP_INTERNAL_ERROR); assert(!response.payload && !events.count);
    }
    assert(completed); json_set_alloc_funcs(json_malloc_original,json_free_original);
    assert(!response.payload && !events.count && sqlite3_get_autocommit(services.db)); protocol_request_free(&req);
    out=get(&learner,input); assert(out.count==3); answer_page_free(&out);
}

/**
 * @brief Kiểm chứng <code>handler</code> <code>failure</code> <code>after</code> hết thời
 *   gian chờ chốt giao dịch bằng dữ liệu thử.
 */
static void test_handler_failure_after_timeout_commit(void)
{
    expired_room(); ProtocolRequest req=request(json_pack("{s:i,s:i}","exam_id",50,"answers_revision",0));
    ProtocolResponse response={0}; EventBatch events={0}; AppError error={0};
    json_get_alloc_funcs(&json_malloc_original,&json_free_original); json_set_alloc_funcs(json_allocate,json_free_original);
    fail_json_allocation=true;
    EXPECT(handle_get_exam_answers(&services,&owner,&req,now,&response,&events,&error),APP_INTERNAL_ERROR);
    fail_json_allocation=false; json_set_alloc_funcs(json_malloc_original,json_free_original);
    assert(!response.payload && error.code==APP_INTERNAL_ERROR && scalar("SELECT closed_at FROM exams WHERE id=50")==now);
    check_timeout_events(&events); event_batch_free(&events);
    OK(handle_get_exam_answers(&services,&owner,&req,now,&response,&events,NULL));
    assert(!events.count); protocol_response_free(&response); protocol_request_free(&req);
}

/**
 * @brief Sao chép cơ sở dữ liệu.
 * @param[in] to Kết nối SQLite do bên gọi mở do bên gọi cung cấp.
 * @param[in] from Kết nối SQLite do bên gọi mở do bên gọi cung cấp.
 */
static void copy_db(sqlite3 *to,sqlite3 *from)
{
    sqlite3_backup *copy=sqlite3_backup_init(to,"main",from,"main"); assert(copy);
    assert(sqlite3_backup_step(copy,-1)==SQLITE_DONE && sqlite3_backup_finish(copy)==SQLITE_OK);
}
/**
 * @brief Kiểm chứng <code>wal</code> bản dữ liệu cố định <code>and</code> <code>reader</code>
 *   <code>with</code> <code>writer</code> bằng dữ liệu thử.
 */
static void test_wal_snapshot_and_reader_with_writer(void)
{
    sparse(); char path[]="/tmp/nihonquiz-answer-reader-XXXXXX"; int fd=mkstemp(path); assert(fd>=0); close(fd);
    sqlite3 *original=services.db,*file=NULL,*other=NULL; assert(sqlite3_open(path,&file)==SQLITE_OK); copy_db(file,original);
    sql_db(file,"PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON"); assert(sqlite3_open(path,&other)==SQLITE_OK); services.db=file;
    sql_db(other,"BEGIN IMMEDIATE");
    AnswerPageInput input={21,3,0,1}; AnswerPage out=get(&learner,input); answer_page_free(&out);
    sql_db(other,"ROLLBACK"); OK(database_begin_read(file));
    OK(repo_get_exam_answers_tx(file,3,&input,&out,NULL)); answer_page_free(&out);
    sql_db(other,"DELETE FROM answers WHERE exam_id=21 AND user_id=3 AND position=5");
    input.after_position=1; OK(repo_get_exam_answers_tx(file,3,&input,&out,NULL));
    assert(out.answers_revision==3 && out.answer_count==3 && out.items[0].position==3 && out.next_after_position.has_value);
    answer_page_free(&out); OK(database_commit(file));
    AppError error={0}; EventBatch events={0};
    EXPECT(service_get_exam_answers(&services,&learner,&input,now,&out,&events,&error),APP_ANSWERS_CHANGED);
    assert(error.answers_revision==4 && error.has_answers_revision); empty(&out);
    assert(!sqlite3_close(other) && !sqlite3_close(file)); services.db=original; assert(!unlink(path));
}

/**
 * @brief Kiểm chứng hết thời gian chờ <code>busy</code> bằng dữ liệu thử.
 */
static void test_timeout_busy(void)
{
    expired_room(); char path[]="/tmp/nihonquiz-answer-busy-XXXXXX"; int fd=mkstemp(path); assert(fd>=0); close(fd);
    sqlite3 *original=services.db,*file=NULL,*other=NULL;
    assert(sqlite3_open(path,&file)==SQLITE_OK && sqlite3_open(path,&other)==SQLITE_OK); copy_db(file,original); services.db=file;
    AnswerPageInput input={50,0,0,100}; AnswerPage out={0}; EventBatch events={0};
    sql_db(other,"BEGIN IMMEDIATE");
    EXPECT(service_get_exam_answers(&services,&owner,&input,now,&out,&events,NULL),APP_SERVER_BUSY);
    empty(&out); assert(!events.count && !scalar("SELECT closed_at IS NOT NULL FROM exams WHERE id=50"));
    sql_db(other,"ROLLBACK; BEGIN; SELECT * FROM users");
    EXPECT(service_get_exam_answers(&services,&owner,&input,now,&out,&events,NULL),APP_SERVER_BUSY);
    empty(&out); assert(!events.count && !scalar("SELECT closed_at IS NOT NULL FROM exams WHERE id=50"));
    sql_db(other,"ROLLBACK"); OK(service_get_exam_answers(&services,&owner,&input,now,&out,&events,NULL));
    check_timeout_events(&events); answer_page_free(&out); event_batch_free(&events);
    assert(!sqlite3_close(other) && !sqlite3_close(file)); services.db=original; assert(!unlink(path));
}

/**
 * @brief Tính hoặc chuyển <code>trigger</code> SQLite dùng trong answer_reader_test.
 * @param[in] name Tên của đối tượng đang đọc hoặc ghi trong thao tác này.
 * @return Địa chỉ chuỗi hoặc dãy byte tương ứng với đầu vào.
 */
static char *trigger_sql(const char *name)
{
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,
        "SELECT sql FROM sqlite_schema WHERE type='trigger' AND name=?1",-1,&stmt,NULL)==SQLITE_OK);
    sqlite3_bind_text(stmt,1,name,-1,SQLITE_STATIC); assert(sqlite3_step(stmt)==SQLITE_ROW);
    char *copy=strdup((const char *)sqlite3_column_text(stmt,0)); assert(copy); sqlite3_finalize(stmt); return copy;
}

/**
 * @brief Kiểm chứng <code>previous</code> phần thi <code>and</code> <code>submitted</code>
 *   bằng dữ liệu thử.
 */
static void test_previous_section_and_submitted(void)
{
    sql("BEGIN IMMEDIATE; INSERT INTO bank_question_ids VALUES(100); INSERT INTO bank_question_details(id) VALUES(100);"
        "INSERT INTO questions(id,entry_id,position,topic_id,jlpt_level,question_type,difficulty,prompt_json,correct_option_position) "
        "SELECT 100,100,1,topic_id,'N3',question_type,difficulty,prompt_json,correct_option_position FROM questions WHERE id=1;"
        "INSERT INTO question_options(question_id,position,content_json) SELECT 100,position,content_json FROM question_options WHERE question_id=1;"
        "INSERT INTO exams(id,mode,owner_id,exam_format,jlpt_level,easy_count,medium_count,duration_seconds,created_at) "
        "VALUES(52,'practice',3,'jlpt','N3',2,1,8400,unixepoch()-8401);"
        "INSERT INTO exam_sections SELECT 52,position,section_code,duration_seconds FROM jlpt_test_sections WHERE jlpt_level='N3';"
        "INSERT INTO exam_snapshots SELECT 52,CASE entry_id WHEN 100 THEN 1 WHEN 31 THEN 2 ELSE 3 END,1,entry_id,payload_json "
        "FROM exam_snapshot_source WHERE entry_id IN(31,32,100); COMMIT;");
    start(52,now-6000);
    /* Fixture lựa chọn đã lưu từ phần trước; chỉ bỏ guard thời gian lúc seed lịch sử trong DB RAM, rồi khôi phục. */
    char *guard=trigger_sql("answers_insert_open"); sql("DROP TRIGGER answers_insert_open");
    sql("INSERT INTO answers VALUES(52,3,1,1)"); sql(guard); free(guard);
    EventBatch events={0}; AnswerMutation mutation={0};
    OK(service_exam_update_answer(&services,&learner,&(AnswerUpdateInput){52,3,1},now,&mutation,&events,NULL)); event_batch_free(&events);
    AnswerPageInput input={52,2,0,100}; AnswerPage out=get(&learner,input);
    assert(out.count==2 && out.items[0].position==1 && out.items[1].position==3); answer_page_free(&out);
    Result result={0}; OK(service_exam_submit(&services,&learner,52,now,&result,&events,NULL)); result_free(&result); event_batch_free(&events);
    out=get(&learner,input); assert(out.count==2 && out.answer_count==2); answer_page_free(&out);
}

/**
 * @brief Kiểm chứng <code>large</code> đáp án <code>recovery</code> bằng dữ liệu thử.
 */
static void test_large_answer_recovery(void)
{
    /* 25.000 câu độc lập, mỗi nhóm vừa frame công khai; snapshot được bắt đầu qua helper thật của Quân. */
    sql("BEGIN IMMEDIATE; WITH RECURSIVE n(x) AS(VALUES(100) UNION ALL SELECT x+1 FROM n WHERE x<25099) "
        "INSERT INTO bank_question_ids SELECT x FROM n; INSERT INTO bank_question_details(id,difficulty) SELECT id,1 FROM bank_question_ids WHERE id>=100;"
        "WITH RECURSIVE n(x) AS(VALUES(0) UNION ALL SELECT x+1 FROM n WHERE x<24999) "
        "INSERT INTO questions(id,entry_id,position,topic_id,difficulty,prompt_json,correct_option_position) "
        "SELECT 1000+x,100+x,1,1,1,'{\"blocks\":[{\"type\":\"text\",\"text\":\"Reader bulk\"}]}',1 FROM n;"
        "INSERT INTO question_options(question_id,position,content_json) "
        "SELECT id,1,'{\"blocks\":[{\"type\":\"text\",\"text\":\"A\"}]}' FROM questions WHERE id>=1000;"
        "INSERT INTO question_options(question_id,position,content_json) "
        "SELECT id,2,'{\"blocks\":[{\"type\":\"text\",\"text\":\"B\"}]}' FROM questions WHERE id>=1000;"
        "INSERT INTO exams(id,mode,owner_id,easy_count,duration_seconds) VALUES(60,'practice',3,25000,3600);"
        "INSERT INTO exam_sections VALUES(60,1,'custom',3600);"
        "INSERT INTO exam_snapshots SELECT 60,1,entry_id-99,entry_id,payload_json FROM exam_snapshot_source WHERE entry_id BETWEEN 100 AND 25099; COMMIT;");
    now=clock_unix_seconds(); start(60,now);
    /* Seed batch không chạy lại phép mở/parse 25000 snapshot cho mỗi INSERT; giữ trigger tăng revision. */
    char *guard=trigger_sql("answers_insert_open"); sql("DROP TRIGGER answers_insert_open");
    sql("BEGIN IMMEDIATE; WITH RECURSIVE n(x) AS(VALUES(1) UNION ALL SELECT x+1 FROM n WHERE x<25000) "
        "INSERT INTO answers SELECT 60,3,x,1 FROM n; COMMIT;"); sql(guard); free(guard);
    assert(revision(60,3)==25000 && scalar("SELECT count(*) FROM exam_questions WHERE exam_id=60")==25000);
    int64_t cursor=0,seen=0; size_t pages=0;
    do {
        ProtocolRequest req=request(json_pack("{s:i,s:i,s:I}","exam_id",60,"answers_revision",25000,"after_position",(json_int_t)cursor));
        ProtocolResponse response={0}; EventBatch events={0}; OwnedBytes bytes={0};
        OK(handle_get_exam_answers(&services,&learner,&req,now,&response,&events,NULL));
        OK(protocol_response_encode(&response,&bytes,NULL)); assert(bytes.length<NQ_MAX_FRAME_BYTES && !events.count);
        assert(json_integer_value(json_object_get(response.payload,"answer_count"))==25000);
        json_t *items=json_object_get(response.payload,"items"); assert(json_array_size(items)==100);
        for(size_t i=0;i<json_array_size(items);++i) {
            json_t *item=json_array_get(items,i);
            assert(json_integer_value(json_object_get(item,"position"))==++seen
                && json_integer_value(json_object_get(item,"selected_option_position"))==1);
        }
        json_t *next=json_object_get(response.payload,"next_after_position");
        bool more=!json_is_null(next); if(more) { cursor=json_integer_value(next); assert(cursor==seen); }
        ++pages; owned_bytes_free(&bytes); protocol_response_free(&response); protocol_request_free(&req);
        if(!more) break;
    } while(pages<=250);
    assert(pages==250 && seen==25000);
    AnswerPage out=get(&learner,(AnswerPageInput){60,25000,25000,100}); assert(!out.count && !out.next_after_position.has_value);
    answer_page_free(&out);
}

/**
 * @brief Kiểm chứng đọc <code>failure</code> <code>and</code> <code>no</code>
 *   <code>mutation</code> bằng dữ liệu thử.
 */
static void test_read_failure_and_no_mutation(void)
{
    sparse(); sql("CREATE TEMP TABLE prior_answers AS SELECT * FROM answers; CREATE TEMP TABLE prior_attempts AS SELECT * FROM attempts;");
    AnswerPage out=get(&learner,(AnswerPageInput){21,3,0,2}); answer_page_free(&out);
    assert(!scalar("SELECT count(*) FROM(SELECT * FROM answers EXCEPT SELECT * FROM prior_answers)")
        && !scalar("SELECT count(*) FROM(SELECT * FROM prior_answers EXCEPT SELECT * FROM answers)")
        && !scalar("SELECT count(*) FROM(SELECT * FROM attempts EXCEPT SELECT * FROM prior_attempts)")
        && !scalar("SELECT count(*) FROM(SELECT * FROM prior_attempts EXCEPT SELECT * FROM attempts)"));
    deny_answers=true; sqlite3_set_authorizer(services.db,authorizer,NULL);
    EventBatch events={0}; AppError error={0};
    EXPECT(service_get_exam_answers(&services,&learner,&(AnswerPageInput){21,3,0,100},now,&out,&events,&error),APP_INTERNAL_ERROR);
    sqlite3_set_authorizer(services.db,NULL,NULL); deny_answers=false;
    empty(&out); assert(!events.count && error.message && !strstr(error.message,"SQL"));
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    void (*const tests[])(void)={test_repository_contract,test_sparse_paging_and_closed,test_changed_revision,test_permissions,
        test_handler_validation_and_wire,test_json_envelope_pipeline,test_timeout_and_stale,test_timeout_failure_and_committed_events,
        test_transaction_and_allocations,test_handler_failure_after_timeout_commit,test_wal_snapshot_and_reader_with_writer,test_timeout_busy,
        test_previous_section_and_submitted,test_large_answer_recovery,test_read_failure_and_no_mutation};
    for(size_t i=0;i<sizeof tests/sizeof *tests;++i) { setup(); tests[i](); teardown(); }
    printf("T10 answer-reader: %zu groups, saved choices, paging/revision, permissions, handler/wire, timeout/events, WAL/BUSY and allocations OK\n",
        sizeof tests/sizeof *tests);
    return 0;
}
