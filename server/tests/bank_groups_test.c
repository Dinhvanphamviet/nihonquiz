#define _POSIX_C_SOURCE 200809L
/* T09.2.3 - Đinh Văn Phạm Việt: đọc ngân hàng admin trên schema v6 thật. */
#include "question_bank.h"
#include "../src/question_bank/bank_internal.h"
#include "database.h"
#include "service_context.h"
#include <assert.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define OK(call) assert((call) == APP_OK)
#define EXPECT(call, code) assert((call) == (code))
static const int64_t now = 1000;
static ServiceContext services;
static RequestContext admin, user, anonymous;

/**
 * @brief Tính hoặc chuyển SQLite cơ sở dữ liệu dùng trong bank_groups_test.
 * @param[in,out] db Kết nối SQLite do tầng trên mở, dùng để thực hiện truy vấn của thao tác
 *   này.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 */
static void sql_db(sqlite3 *db, const char *text)
{
    char *message = NULL;
    int rc = sqlite3_exec(db, text, NULL, NULL, &message);
    if (rc != SQLITE_OK) fprintf(stderr, "Fixture SQL: %s\n", message);
    sqlite3_free(message); assert(rc == SQLITE_OK);
}
/**
 * @brief Tính hoặc chuyển SQLite dùng trong bank_groups_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 */
static void sql(const char *text) { sql_db(services.db, text); }

/**
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong bank_groups_test.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @return Giá trị số đã tính cho <code>scalar</code>.
 */
static int64_t scalar(const char *text)
{
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(services.db, text, -1, &stmt, NULL) == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_ROW);
    int64_t result = sqlite3_column_int64(stmt, 0); sqlite3_finalize(stmt); return result;
}

/**
 * @brief Gắn người dùng.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @param[in,out] context Ngữ cảnh do bên gọi chuyển xuống, dùng để xác định kết nối và quyền
 *   khi cần.
 */
static void bind_user(int64_t id, RequestContext *context)
{
    SessionRecord record = {0}; SessionCredentials credentials = {0}; SessionBindingChange change = {0};
    OK(database_begin_immediate(services.db));
    OK(repo_create_session_tx(services.db, id, now, &record, &credentials, NULL));
    OK(database_commit(services.db));
    OK(session_bind_connection(services.sessions, &record, context->connection, &change, NULL));
    session_credentials_clear(&credentials); context->has_session = true;
}

/**
 * @brief Chuẩn bị <code>setup</code> cho các ca kiểm thử gọi hàm này.
 */
static void setup(void)
{
    services = (ServiceContext){0}; assert(sqlite3_open(":memory:", &services.db) == SQLITE_OK);
    FILE *file = fopen("../sql/schema.sql", "rb"); assert(file && !fseek(file, 0, SEEK_END));
    long length = ftell(file); assert(length > 0); rewind(file);
    char *schema = calloc((size_t)length + 1, 1); assert(schema);
    assert(fread(schema, 1, (size_t)length, file) == (size_t)length); fclose(file); sql(schema); free(schema);
    sql("PRAGMA foreign_keys=ON; BEGIN IMMEDIATE;"
        "INSERT INTO users(id,username,display_name,password_hash,role) VALUES"
        "(1,'group_admin','Admin','test-only','admin'),(2,'group_user','User','test-only','user');"
        "INSERT INTO topics(id,name) VALUES(1,'Một'),(2,'Hai');"
        "INSERT INTO assets(id,kind,storage_key,media_type,sha256,byte_size) VALUES"
        "('pic-a','image','private/a.png','image/png',printf('%064d',0),10),"
        "('pic-b','image','private/b.png','image/png',printf('%064d',1),20),"
        "('snd-z','audio','private/z.wav','audio/wav',printf('%064d',2),30),"
        "('unused','image','private/unused.png','image/png',printf('%064d',3),40);"
        "INSERT INTO question_groups(id,difficulty,is_active) VALUES"
        "(10,2,1),(20,NULL,0),(30,3,1),(40,4,1),(50,NULL,0),(60,1,1),(70,NULL,1),(80,NULL,1),(90,1,1);"
        "UPDATE question_groups SET transcript='',instructions_json='{" "\"blocks\":[{\"type\":\"image\",\"asset_version_id\":\"pic-a\"},"
        "{\"type\":\"blank\",\"id\":\"gap\"}]}' WHERE id=50;"
        "INSERT INTO stimuli(group_id,position,label,content_json) VALUES"
        "(50,2,'','{\"blocks\":[{\"type\":\"text\",\"text\":\"二\"}]}'),"
        "(50,1,NULL,'{\"blocks\":[{\"type\":\"audio\",\"asset_version_id\":\"snd-z\"}]}');"
        "INSERT INTO questions(id,group_id,position,topic_id,jlpt_level,question_type,difficulty,prompt_json,correct_option_position,is_active) VALUES"
        "(100,10,1,1,NULL,NULL,2,'{\"blocks\":[]}',2,1),"
        "(300,30,2,2,'N5','kanji_reading',5,'{\"blocks\":[]}',2,1),"
        "(301,30,1,1,'N5','kanji_reading',1,'{\"blocks\":[]}',2,1),"
        "(400,40,1,1,NULL,NULL,4,'{\"blocks\":[]}',2,0),"
        "(501,50,2,2,NULL,NULL,5,'{\"blocks\":[{\"type\":\"paragraph\",\"children\":[{\"type\":\"image\",\"asset_version_id\":\"pic-a\"}]}]}',2,1),"
        "(502,50,1,1,NULL,NULL,1,'{\"blocks\":[]}',3,0),"
        "(600,60,1,2,'N5','kanji_reading',1,'{\"blocks\":[]}',2,1),"
        "(700,70,1,1,NULL,NULL,3,'{\"blocks\":[]}',2,1),"
        "(900,90,1,2,'N5','listening_quick',1,'{\"blocks\":[{\"type\":\"audio\",\"asset_version_id\":\"snd-z\"}]}',2,1);"
        "UPDATE questions SET prompt_json='{\"blocks\":[{\"type\":\"text\",\"text\":\"問題\"}]}' WHERE id IN (100,300,301,400,600,700);"
        "UPDATE questions SET target_ref_id='gap' WHERE id=501;"
        "UPDATE questions SET target_ref_id='missing' WHERE id=700;"
        "INSERT INTO question_options(question_id,position,content_json) "
        "SELECT q.id,n,'{\"blocks\":[{\"type\":\"text\",\"text\":\"答え\"}]}' FROM questions q "
        "CROSS JOIN (SELECT 2 n UNION ALL SELECT 1) WHERE q.id NOT IN (502,900);"
        "INSERT INTO question_options(question_id,position,content_json) VALUES"
        "(600,4,'{\"blocks\":[{\"type\":\"text\",\"text\":\"四\"}]}'),"
        "(600,3,'{\"blocks\":[{\"type\":\"text\",\"text\":\"三\"}]}');"
        "UPDATE question_options SET content_json='{\"blocks\":[{\"type\":\"image\",\"asset_version_id\":\"pic-b\"}]}' WHERE question_id=501 AND position=1;"
        "INSERT INTO question_options(question_id,position,presentation) SELECT q.id,n,'number_only' FROM questions q "
        "CROSS JOIN (SELECT 3 n UNION ALL SELECT 1 UNION ALL SELECT 2) WHERE q.id IN (502,900); COMMIT;");
    admin = (RequestContext){.hello_complete=true, .connection={1,1}};
    user = (RequestContext){.hello_complete=true, .connection={2,1}};
    anonymous = (RequestContext){.hello_complete=true, .connection={3,1}};
    OK(session_registry_create(&services.sessions, NULL)); bind_user(1, &admin); bind_user(2, &user);
}

/**
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong bank_groups_test.
 */
static void teardown(void)
{
    assert(sqlite3_get_autocommit(services.db) && sqlite3_next_stmt(services.db, NULL) == NULL);
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db) == SQLITE_OK);
}

/**
 * @brief Tính hoặc chuyển bộ lọc dùng trong bank_groups_test.
 * @return Giá trị kiểu <code>BankFilter</code> tương ứng với kết quả xử lý.
 */
static BankFilter filter(void) { return (BankFilter){.page={20,0}}; }

/**
 * @brief Tính hoặc chuyển yêu cầu dùng trong bank_groups_test.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in] payload Nội dung của yêu cầu hoặc phản hồi trước khi thêm header frame.
 * @return Giá trị kiểu <code>ProtocolRequest</code> tương ứng với kết quả xử lý.
 */
static ProtocolRequest request(ProtocolAction action, const char *payload)
{
    ProtocolRequest result = {.version=1, .action=action};
    strcpy(result.request_id, "bank_groups_1"); strcpy(result.action_name, protocol_action_string(action));
    result.payload = json_loads(payload, 0, NULL); assert(result.payload); return result;
}

/**
 * @brief Tách và kiểm tra dữ liệu trao đổi trên mạng yêu cầu.
 * @param[out] request_value Request đã giải mã, chứa mã yêu cầu, action và payload do bên gọi
 *   cung cấp.
 */
static void parse_wire_request(ProtocolRequest *request_value)
{
    json_t *root=json_pack("{s:i,s:s,s:s,s:s,s:O}","version",1,"type","request","request_id",request_value->request_id,
        "action",request_value->action_name,"payload",request_value->payload); assert(root);
    char *bytes=json_dumps(root,JSON_COMPACT); assert(bytes); json_decref(root);
    ProtocolRequest parsed={0}; bool close=true;
    OK(protocol_parse_request((const unsigned char *)bytes,strlen(bytes),&parsed,&close,NULL)); assert(!close);
    free(bytes); protocol_request_free(request_value); *request_value=parsed;
}

/**
 * @brief Tính hoặc chuyển <code>encoded</code> dùng trong bank_groups_test.
 * @param[in] response Phản hồi chứa ID/action của request và nội dung hoặc mã lỗi do bên gọi
 *   cung cấp.
 */
static void encoded(const ProtocolResponse *response)
{
    OwnedBytes bytes = {0}; OK(protocol_response_encode(response, &bytes, NULL));
    assert(bytes.length <= NQ_MAX_FRAME_BYTES); owned_bytes_free(&bytes);
}

/**
 * @brief Kiểm tra <code>contains</code>.
 * @param[in] page Giá trị trang dữ liệu do bên gọi truyền vào.
 * @param[in] id ID của đối tượng được xác định bởi thao tác và bảng đang truy vấn.
 * @return true khi <code>contains</code>; false khi không thỏa điều kiện đó.
 */
static bool contains(const BankGroupPage *page, int64_t id)
{ for (size_t i=0; i<page->count; ++i) if (page->items[i].id == id) return true; return false; }

/**
 * @brief Kiểm chứng <code>repository</code> <code>contract</code> bằng dữ liệu thử.
 */
static void test_repository_contract(void)
{
    BankFilter f = filter(); BankGroupPage page = {0}; BankGroupDetail detail = {0}; BankReadiness ready = {0}; bool referenced = false;
    EXPECT(repo_bank_list_groups_tx(services.db, &f, &page, NULL), APP_INVALID_STATE);
    EXPECT(repo_bank_get_group_tx(services.db, 10, &detail, NULL), APP_INVALID_STATE);
    EXPECT(repo_bank_group_is_referenced_tx(services.db, 10, &referenced, NULL), APP_INVALID_STATE);
    EXPECT(repo_bank_get_group_readiness_tx(services.db, 10, &ready, NULL), APP_INVALID_STATE);
    OK(database_begin_read(services.db));
    EXPECT(repo_bank_get_group_tx(services.db, 999, &detail, NULL), APP_QUESTION_NOT_FOUND);
    EXPECT(repo_bank_group_is_referenced_tx(services.db, 999, &referenced, NULL), APP_QUESTION_NOT_FOUND);
    EXPECT(repo_bank_get_group_readiness_tx(services.db, 999, &ready, NULL), APP_QUESTION_NOT_FOUND);
    EXPECT(repo_bank_get_group_tx(services.db, 0, &detail, NULL), APP_INVALID_PAYLOAD);
    EXPECT(repo_bank_get_group_tx(services.db, NQ_MAX_SAFE_INTEGER+1, &detail, NULL), APP_INVALID_PAYLOAD);
    f.page.limit=101; EXPECT(repo_bank_list_groups_tx(services.db, &f, &page, NULL), APP_INVALID_PAYLOAD);
    f=filter(); OK(repo_bank_list_groups_tx(services.db, &f, &page, NULL));
    assert(!sqlite3_get_autocommit(services.db) && page.count == 9 && !detail.instructions.json.data);
    bank_group_page_free(&page); OK(database_commit(services.db));
}

/**
 * @brief Kiểm chứng <code>pagination</code> bằng dữ liệu thử.
 */
static void test_pagination(void)
{
    BankFilter f=filter(); f.page.limit=4; BankGroupPage page={0};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(page.count==4 && page.has_more && page.items[0].id==90 && page.items[3].id==60);
    bank_group_page_free(&page); f.page.offset=4;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(page.count==4 && page.has_more && page.items[0].id==50 && page.items[3].id==20);
    bank_group_page_free(&page); f.page.offset=8;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(page.count==1 && !page.has_more && page.items[0].id==10); bank_group_page_free(&page);
    f.page.offset=NQ_MAX_SAFE_INTEGER;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(!page.count && !page.has_more && page.page.offset==NQ_MAX_SAFE_INTEGER); bank_group_page_free(&page);
}

/**
 * @brief Kiểm chứng bản tóm tắt câu hỏi <code>difficulty</code> bằng dữ liệu thử.
 */
static void test_summary_question_difficulty(void)
{
    sql("UPDATE question_groups SET difficulty=5 WHERE id=60;"
        "UPDATE question_groups SET difficulty=4 WHERE id=90;");
    BankFilter f=filter();BankGroupPage page={0};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    for(size_t i=0;i<page.count;++i){
        const BankGroupSummary *item=&page.items[i];
        assert(item->question_difficulty.has_value==(item->question_count==1));
        if(item->id==60)assert(item->difficulty.value==5&&item->question_difficulty.value==1);
        if(item->id==90)assert(item->difficulty.value==4&&item->question_difficulty.value==1);
        if(item->id==30)assert(item->question_count==2&&!item->question_difficulty.has_value);
    }
    bank_group_page_free(&page);
    f.question_difficulty=(NullableInt){true,5};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(contains(&page,30));
    for(size_t i=0;i<page.count;++i)if(page.items[i].id==30)
        assert(page.items[i].question_count==2&&!page.items[i].question_difficulty.has_value);
    bank_group_page_free(&page);
    OK(database_begin_read(services.db));
    BankGroupSummary summary={0};OK(repo_bank_get_group_summary_tx(services.db,60,&summary,NULL));
    assert(summary.difficulty.value==5&&summary.question_difficulty.has_value&&summary.question_difficulty.value==1);
    OK(database_commit(services.db));
    ProtocolRequest req=request(ACTION_BANK_LIST_GROUPS,"{\"entry_kind\":\"single\",\"question_type\":\"kanji_reading\"}");
    ProtocolResponse response={0};EventBatch events={0};
    OK(handle_bank_list_groups(&services,&admin,&req,now,&response,&events,NULL));encoded(&response);
    json_t *item=json_array_get(json_object_get(response.payload,"items"),0);
    assert(json_integer_value(json_object_get(item,"id"))==60);
    assert(json_integer_value(json_object_get(item,"difficulty"))==5);
    assert(json_integer_value(json_object_get(item,"question_difficulty"))==1);
    protocol_response_free(&response);protocol_request_free(&req);
}

/**
 * @brief Kiểm chứng <code>filters</code> bằng dữ liệu thử.
 */
static void test_filters(void)
{
    BankFilter f=filter(); BankGroupPage page={0};
    f.topic_id=(NullableInt){true,1}; f.question_difficulty=(NullableInt){true,5};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(!contains(&page,30) && !page.count); bank_group_page_free(&page);
    f.topic_id.value=2;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(page.count==2 && contains(&page,30) && contains(&page,50)); bank_group_page_free(&page);
    f.has_jlpt_level=true; f.jlpt_level=LEVEL_N5; f.has_question_type=true; f.question_type=QUESTION_KANJI_READING;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL)); assert(page.count==1 && contains(&page,30)); bank_group_page_free(&page);
    f.jlpt_level=LEVEL_NONE;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL)); assert(!page.count); bank_group_page_free(&page);
    f=filter(); f.has_jlpt_level=true; f.has_question_type=true;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(contains(&page,10) && contains(&page,40) && contains(&page,50) && !contains(&page,80) && !contains(&page,30)); bank_group_page_free(&page);
    f=filter(); f.has_group_difficulty=true;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL)); assert(page.count==4 && contains(&page,20) && contains(&page,80)); bank_group_page_free(&page);
    f.group_difficulty=(NullableInt){true,3};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL)); assert(page.count==1 && contains(&page,30)); bank_group_page_free(&page);
    f=filter(); f.is_active=(NullableBool){true,false};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL)); assert(page.count==2 && contains(&page,20) && contains(&page,50)); bank_group_page_free(&page);
    f=filter(); f.topic_id=(NullableInt){true,999};
    EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INVALID_PAYLOAD); assert(!page.items);
    f=filter(); f.has_question_type=true; f.question_type=(QuestionType)999;
    EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INVALID_PAYLOAD);
    f=filter(); f.has_jlpt_level=true; f.jlpt_level=(JlptLevel)-1;
    EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INVALID_PAYLOAD);
}

/**
 * @brief Classify the complete aggregate before page boundaries, regardless of question
 *   filters/readiness.
 */
static void test_entry_kind_filters(void)
{
    sql("BEGIN;INSERT INTO question_groups(id,is_active,difficulty) VALUES(1000,0,2);"
        "INSERT INTO stimuli(group_id,position,content_json) VALUES(1000,1,'{\"blocks\":[{\"type\":\"blank\",\"id\":\"gap1\"}]}');"
        "INSERT INTO questions(id,group_id,position,topic_id,jlpt_level,question_type,difficulty,prompt_json,target_ref_id,correct_option_position) "
        "VALUES(10000,1000,1,1,'N5','text_grammar',2,'{\"blocks\":[{\"type\":\"text\",\"text\":\"Choose\"}]}','gap1',1);"
        "INSERT INTO question_options(question_id,position,content_json) SELECT 10000,n,'{\"blocks\":[{\"type\":\"text\",\"text\":\"A\"}]}' "
        "FROM (SELECT 1 n UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4);COMMIT;");
    const int64_t singles[]={70,60,40,10}, groups[]={1000,90,80,50,30,20};
    for(int kind=BANK_ENTRY_SINGLE;kind<=BANK_ENTRY_GROUP;++kind) {
        BankFilter f=filter();f.entry_kind=(BankEntryKind)kind;f.page.limit=2;
        const int64_t *ids=kind==BANK_ENTRY_SINGLE?singles:groups;
        size_t count=kind==BANK_ENTRY_SINGLE?4:6;
        for(size_t offset=0;offset<=count;offset+=2) {
            BankGroupPage page={0};f.page.offset=(int64_t)offset;
            OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
            assert(page.count==(offset<count?2:0) && page.has_more==(offset+2<count));
            for(size_t i=0;i<page.count;++i)assert(page.items[i].id==ids[offset+i]);
            bank_group_page_free(&page);
        }
    }
    BankFilter f=filter();BankGroupPage page={0};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));assert(page.count==10);bank_group_page_free(&page);
    f.entry_kind=BANK_ENTRY_SINGLE;f.topic_id=(NullableInt){true,2};f.question_difficulty=(NullableInt){true,5};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));assert(!page.count);bank_group_page_free(&page);
    f.entry_kind=BANK_ENTRY_GROUP;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));assert(page.count==2&&contains(&page,30)&&contains(&page,50));bank_group_page_free(&page);
    f=filter();f.entry_kind=BANK_ENTRY_SINGLE;f.is_active=(NullableBool){true,false};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));assert(!page.count);bank_group_page_free(&page);
    f=filter();f.entry_kind=BANK_ENTRY_GROUP;f.has_question_type=true;f.question_type=QUESTION_TEXT_GRAMMAR;f.has_jlpt_level=true;f.jlpt_level=LEVEL_N5;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));assert(page.count==1&&page.items[0].id==1000);bank_group_page_free(&page);
    f.entry_kind=BANK_ENTRY_SINGLE;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));assert(!page.count);bank_group_page_free(&page);
    sql("INSERT INTO stimuli(group_id,position,content_json) VALUES(10,1,'{\"blocks\":[{\"type\":\"text\",\"text\":\"Shared\"}]}'),(60,1,'{\"blocks\":[{\"type\":\"text\",\"text\":\"Shared\"}]}');");
    f=filter();f.entry_kind=BANK_ENTRY_SINGLE;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));assert(!contains(&page,10)&&contains(&page,60));bank_group_page_free(&page);
    f.entry_kind=BANK_ENTRY_GROUP;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));assert(contains(&page,10)&&!contains(&page,60));bank_group_page_free(&page);
    f=filter();f.entry_kind=(BankEntryKind)3;
    EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INVALID_PAYLOAD);
    f.entry_kind=(BankEntryKind)-1;EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INVALID_PAYLOAD);
    ProtocolRequest req=request(ACTION_BANK_LIST_GROUPS,"{\"entry_kind\":\"single\",\"limit\":1,\"offset\":1}");
    parse_wire_request(&req);ProtocolResponse response={0};EventBatch events={0};
    OK(handle_bank_list_groups(&services,&admin,&req,now,&response,&events,NULL));encoded(&response);
    assert(json_integer_value(json_object_get(json_array_get(json_object_get(response.payload,"items"),0),"id"))==60);
    assert(json_is_true(json_object_get(response.payload,"has_more")));
    protocol_response_free(&response);protocol_request_free(&req);
}

/**
 * @brief Kiểm chứng bị thiếu chủ đề bộ lọc bằng dữ liệu thử.
 */
static void test_missing_topic_filter(void)
{
    BankFilter f=filter(); f.topic_id=(NullableInt){true,999}; BankGroupPage page={0};
    EXPECT(service_bank_list_groups(&services,&anonymous,&f,now,&page,NULL),APP_AUTH_REQUIRED);
    EXPECT(service_bank_list_groups(&services,&user,&f,now,&page,NULL),APP_FORBIDDEN);
    EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INVALID_PAYLOAD);
    f.page.offset=NQ_MAX_SAFE_INTEGER;
    EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INVALID_PAYLOAD);
    assert(!page.items && sqlite3_get_autocommit(services.db));
    OK(database_begin_read(services.db));
    EXPECT(repo_bank_list_groups_tx(services.db,&f,&page,NULL),APP_INVALID_PAYLOAD);
    assert(!sqlite3_get_autocommit(services.db)); OK(database_commit(services.db));
    /* Chủ đề tồn tại nhưng chưa có câu/nhóm phải giữ trang rỗng thành công. */
    sql("INSERT INTO topics(id,name) VALUES(3,'Chưa có câu');");
    f=filter(); f.topic_id=(NullableInt){true,3};
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(!page.count && !page.has_more && page.page.limit==20); bank_group_page_free(&page);

    EventBatch events={0}; ProtocolResponse response={0}; AppError error={0};
    ProtocolRequest req=request(ACTION_BANK_LIST_GROUPS,"{\"topic_id\":999}"); parse_wire_request(&req);
    EXPECT(handle_bank_list_groups(&services,&admin,&req,now,&response,&events,&error),APP_INVALID_PAYLOAD);
    assert(error.code==APP_INVALID_PAYLOAD && !response.payload && !events.count);
    OK(protocol_build_error(&req,&error,now,&response,NULL));
    OwnedBytes bytes={0}; OK(protocol_response_encode(&response,&bytes,NULL));
    json_t *root=json_loadb((const char *)bytes.data,bytes.length,0,NULL); assert(root);
    assert(!strcmp(json_string_value(json_object_get(json_object_get(root,"error"),"code")),"INVALID_PAYLOAD"));
    json_decref(root); owned_bytes_free(&bytes); protocol_response_free(&response); protocol_request_free(&req);
    req=request(ACTION_BANK_LIST_GROUPS,"{\"topic_id\":3}"); parse_wire_request(&req);
    OK(handle_bank_list_groups(&services,&admin,&req,now,&response,&events,NULL)); encoded(&response);
    assert(json_array_size(json_object_get(response.payload,"items"))==0 && json_is_false(json_object_get(response.payload,"has_more")));
    protocol_response_free(&response); protocol_request_free(&req);
}

/**
 * @brief Kiểm chứng điều kiện sẵn sàng bằng dữ liệu thử.
 */
static void test_readiness(void)
{
    OK(database_begin_read(services.db));
    const int64_t ids[]={10,20,40,60,70,80,90};
    const bool eligible[]={true,false,false,true,false,false,true};
    for(size_t i=0;i<sizeof ids/sizeof *ids;++i) {
        BankReadiness value={0}; OK(repo_bank_get_group_readiness_tx(services.db,ids[i],&value,NULL));
        if (value.eligible_now!=eligible[i] || value.jlpt_options_valid.has_value!=eligible[i])
            fprintf(stderr,"Readiness group %lld: eligible=%d, has_jlpt=%d, jlpt=%d\n",(long long)ids[i],value.eligible_now,value.jlpt_options_valid.has_value,value.jlpt_options_valid.value);
        assert(value.eligible_now==eligible[i] && value.jlpt_options_valid.has_value==eligible[i]);
        assert(value.jlpt_options_valid.value==(ids[i]==60 || ids[i]==90));
    }
    OK(database_commit(services.db));
    BankFilter f=filter(); BankGroupPage page={0}; OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    for(size_t i=0;i<page.count;++i) {
        assert(page.items[i].question_count>=0);
        if(page.items[i].id==20 || page.items[i].id==80) assert(page.items[i].question_count==0);
        if(page.items[i].id==40) assert(page.items[i].question_count==1 && !page.items[i].readiness.eligible_now);
    }
    bank_group_page_free(&page);
}

/**
 * @brief Kiểm chứng <code>detail</code> <code>and</code> <code>ownership</code> bằng dữ liệu
 *   thử.
 */
static void test_detail_and_ownership(void)
{
    BankGroupDetail group={0}; OK(service_bank_get_group(&services,&admin,50,now,&group,NULL));
    assert(group.id==50 && !group.is_active && !group.readiness.eligible_now && !group.readiness.jlpt_options_valid.has_value);
    assert(!group.difficulty.has_value && group.transcript.data && !group.transcript.length);
    assert(group.stimulus_count==2 && group.stimuli[0].position==1 && !group.stimuli[0].label.data);
    assert(group.stimuli[1].position==2 && group.stimuli[1].label.data && !group.stimuli[1].label.length);
    assert(group.question_count==2 && group.questions[0].id==502 && group.questions[1].id==501);
    assert(!group.questions[0].is_active && group.questions[0].correct_option_position==3);
    assert(group.questions[0].option_count==3 && group.questions[0].options[0].position==1);
    assert(group.questions[0].options[0].presentation==OPTION_NUMBER_ONLY && !group.questions[0].options[0].content.json.data);
    assert(group.questions[1].topic_id==2 && group.questions[1].difficulty==5 && !strcmp(group.questions[1].target_ref_id.data,"gap"));
    assert(group.asset_count==3 && !strcmp(group.assets[0].id.data,"pic-a") && !strcmp(group.assets[1].id.data,"pic-b") && !strcmp(group.assets[2].id.data,"snd-z"));
    sql("UPDATE question_groups SET transcript='changed' WHERE id=50; UPDATE stimuli SET label='changed' WHERE group_id=50;");
    assert(!group.transcript.length && !group.stimuli[0].label.data && group.assets[2].byte_size==30);
    bank_group_detail_free(&group); bank_group_detail_free(&group);
    OK(service_bank_get_group(&services,&admin,20,now,&group,NULL));
    assert(!group.question_count && !group.stimulus_count && !group.asset_count && !group.transcript.data);
    bank_group_detail_free(&group);
}

/**
 * @brief Kiểm chứng mảng <code>growth</code> bằng dữ liệu thử.
 */
static void test_array_growth(void)
{
    sql("BEGIN; WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n WHERE x<12) "
        "INSERT INTO questions(id,group_id,position,topic_id,difficulty,prompt_json,correct_option_position) "
        "SELECT 2100-x,20,x,1,2,'{\"blocks\":[{\"type\":\"text\",\"text\":\"test\"}]}',2 FROM n;"
        "INSERT INTO question_options(question_id,position,content_json) SELECT q.id,n,'{\"blocks\":[{\"type\":\"text\",\"text\":\"option\"}]}' "
        "FROM questions q CROSS JOIN (SELECT 6 n UNION ALL SELECT 3 UNION ALL SELECT 1 UNION ALL SELECT 4 UNION ALL SELECT 2 UNION ALL SELECT 5) WHERE group_id=20;"
        "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n WHERE x<7) "
        "INSERT INTO stimuli(group_id,position,content_json) SELECT 20,x,'{\"blocks\":[{\"type\":\"text\",\"text\":\"stimulus\"}]}' FROM n;"
        "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n WHERE x<5) "
        "INSERT INTO assets(id,kind,storage_key,media_type,sha256,byte_size) SELECT 'extra-'||x,'image','private-extra-'||x,'image/png',printf('%064d',x),x FROM n;"
        "UPDATE question_groups SET instructions_json=(SELECT json_object('blocks',json_group_array(json_object('type','image','asset_version_id',id))) "
        "FROM assets WHERE id LIKE 'extra-%') WHERE id=20; COMMIT;");
    BankGroupDetail group={0}; OK(service_bank_get_group(&services,&admin,20,now,&group,NULL));
    assert(group.question_count==12 && group.stimulus_count==7 && group.asset_count==5);
    for(size_t i=0;i<group.question_count;++i) {
        assert(group.questions[i].position==(int64_t)i+1 && group.questions[i].id==2099-(int64_t)i);
        assert(group.questions[i].option_count==6 && group.questions[i].options[5].position==6);
    }
    bank_group_detail_free(&group);
}

/**
 * @brief Kiểm chứng <code>referenced</code> <code>waiting</code> bản dữ liệu cố định bằng dữ
 *   liệu thử.
 */
static void test_referenced_waiting_snapshot(void)
{
    sql("INSERT INTO exams(id,mode,room_code,owner_id,easy_count,duration_seconds) VALUES(1,'room','WAIT',1,1,300);"
        "INSERT INTO exam_sections(exam_id,position,section_code,duration_seconds) VALUES(1,1,'custom',300);"
        "INSERT INTO exam_groups(exam_id,section_position,position,group_id,payload_json) SELECT 1,1,1,10,payload_json FROM bank_group_payloads WHERE group_id=10;");
    BankGroupDetail group={0}; OK(service_bank_get_group(&services,&admin,10,now,&group,NULL)); assert(group.is_referenced);
    bank_group_detail_free(&group);
    BankFilter f=filter(); BankGroupPage page={0}; OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(page.items[page.count-1].id==10 && page.items[page.count-1].is_referenced); bank_group_page_free(&page);
    assert(scalar("SELECT started_at IS NULL FROM exams WHERE id=1")==1);
    assert(scalar("SELECT count(*) FROM exam_groups WHERE group_id=10")==1);
}

/**
 * @brief Kiểm chứng <code>permissions</code> bằng dữ liệu thử.
 */
static void test_permissions(void)
{
    BankFilter f=filter(); BankGroupPage page={0}; BankGroupDetail group={0};
    EXPECT(service_bank_list_groups(&services,&anonymous,&f,now,&page,NULL),APP_AUTH_REQUIRED);
    EXPECT(service_bank_get_group(&services,&anonymous,50,now,&group,NULL),APP_AUTH_REQUIRED);
    EXPECT(service_bank_list_groups(&services,&user,&f,now,&page,NULL),APP_FORBIDDEN);
    EXPECT(service_bank_get_group(&services,&user,50,now,&group,NULL),APP_FORBIDDEN);
    RequestContext spoof=user; spoof.user_id=1; spoof.session_id=1;
    EXPECT(service_bank_get_group(&services,&spoof,50,now,&group,NULL),APP_FORBIDDEN);
    spoof=admin; ++spoof.connection.generation;
    EXPECT(service_bank_get_group(&services,&spoof,50,now,&group,NULL),APP_INVALID_SESSION);
    spoof=admin; spoof.hello_complete=false;
    EXPECT(service_bank_list_groups(&services,&spoof,&f,now,&page,NULL),APP_HANDSHAKE_REQUIRED);
    EXPECT(service_bank_get_group(&services,&admin,50,now+86400,&group,NULL),APP_INVALID_SESSION);
    sql("UPDATE users SET role='user' WHERE id=1;");
    EXPECT(service_bank_get_group(&services,&admin,50,now,&group,NULL),APP_FORBIDDEN);
    sql("UPDATE users SET role='admin' WHERE id=1; UPDATE user_sessions SET revoked_at=1001 WHERE user_id=1;");
    EXPECT(service_bank_list_groups(&services,&admin,&f,now+2,&page,NULL),APP_INVALID_SESSION);
    assert(!page.items && !group.instructions.json.data);
}

/**
 * @brief Kiểm chứng <code>handler</code> dữ liệu trao đổi trên mạng bằng dữ liệu thử.
 */
static void test_handler_wire(void)
{
    EventBatch events={0}; ProtocolResponse response={0};
    ProtocolRequest req=request(ACTION_BANK_GET_GROUP,"{\"group_id\":50,\"role\":\"admin\",\"user_id\":1}");
    parse_wire_request(&req);
    EXPECT(handle_bank_get_group(&services,&user,&req,now,&response,&events,NULL),APP_FORBIDDEN);
    OK(handle_bank_get_group(&services,&admin,&req,now,&response,&events,NULL)); encoded(&response);
    json_t *group=json_object_get(response.payload,"group"), *questions=json_object_get(group,"questions");
    json_t *question=json_array_get(questions,0), *option=json_array_get(json_object_get(question,"options"),0);
    assert(json_is_null(json_object_get(question,"jlpt_level")) && json_is_null(json_object_get(question,"question_type")));
    assert(json_is_null(json_object_get(option,"content")) && json_integer_value(json_object_get(question,"correct_option_position"))==3);
    assert(json_is_null(json_object_get(group,"difficulty")) && json_is_null(json_object_get(group,"jlpt_options_valid")));
    char *json=json_dumps(response.payload,JSON_COMPACT); assert(json && !strstr(json,"storage_key") && !strstr(json,"private/")); free(json);
    assert(!events.items && !events.count); protocol_response_free(&response); protocol_request_free(&req);
    req=request(ACTION_BANK_LIST_GROUPS,"{\"limit\":1,\"offset\":0,\"is_active\":false,\"group_difficulty\":null,\"ignored\":true}");
    parse_wire_request(&req);
    OK(handle_bank_list_groups(&services,&admin,&req,now,&response,&events,NULL)); encoded(&response);
    assert(json_is_true(json_object_get(response.payload,"has_more")) && json_array_size(json_object_get(response.payload,"items"))==1);
    assert(json_integer_value(json_object_get(json_array_get(json_object_get(response.payload,"items"),0),"id"))==50);
    protocol_response_free(&response); protocol_request_free(&req);
    req=request(ACTION_BANK_GET_GROUP,"{\"group_id\":999}");
    EXPECT(handle_bank_get_group(&services,&admin,&req,now,&response,&events,NULL),APP_QUESTION_NOT_FOUND);
    assert(!response.payload); protocol_request_free(&req);
}

/**
 * @brief Kiểm chứng <code>bad</code> <code>payloads</code> bằng dữ liệu thử.
 */
static void test_bad_payloads(void)
{
    const char *payloads[]={"{\"limit\":null}","{\"offset\":-1}","{\"limit\":101}","{\"is_active\":1}",
        "{\"topic_id\":null}","{\"question_difficulty\":2.0}","{\"group_difficulty\":0}","{\"group_difficulty\":\"1\"}",
        "{\"jlpt_level\":\"N9\"}","{\"question_type\":\"unknown\"}","{\"question_type\":false}","{\"jlpt_level\":5}","{\"entry_kind\":null}","{\"entry_kind\":1}","{\"entry_kind\":true}",
        "{\"entry_kind\":\"all\"}","{\"entry_kind\":\"\"}","{\"entry_kind\":[]}","{\"entry_kind\":\"Group\"}"};
    EventBatch events={0}; ProtocolResponse response={0};
    for(size_t i=0;i<sizeof payloads/sizeof *payloads;++i) {
        ProtocolRequest req=request(ACTION_BANK_LIST_GROUPS,payloads[i]);
        EXPECT(protocol_validate_request_payload(ACTION_BANK_LIST_GROUPS,req.payload),APP_INVALID_PAYLOAD);
        EXPECT(handle_bank_list_groups(&services,&admin,&req,now,&response,&events,NULL),APP_INVALID_PAYLOAD);
        assert(!response.payload && !events.count); protocol_request_free(&req);
    }
    ProtocolRequest req=request(ACTION_BANK_GET_GROUP,"{\"group_id\":2.0}");
    EXPECT(handle_bank_get_group(&services,&admin,&req,now,&response,&events,NULL),APP_INVALID_PAYLOAD);
    protocol_request_free(&req);
}

/**
 * @brief Tính hoặc chuyển <code>deny</code> chốt giao dịch dùng trong bank_groups_test.
 * @param[in] context Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] action Giá trị lệnh do bên gọi truyền vào.
 * @param[in] first Chuỗi hoặc dãy byte <code>first</code> do bên gọi cung cấp.
 * @param[in] second Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] db Tham số chung của giao diện. Hàm này bỏ qua.
 * @param[in] trigger Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Số âm, 0 hoặc số dương theo thứ tự của hai phần tử khi so sánh.
 */
static int deny_commit(void *context, int action, const char *first, const char *second, const char *db, const char *trigger)
{
    (void)context; (void)second; (void)db; (void)trigger;
    return action==SQLITE_TRANSACTION && !strcmp(first,"COMMIT") ? SQLITE_DENY : SQLITE_OK;
}

/**
 * @brief Kiểm chứng <code>transaction</code> <code>errors</code> bằng dữ liệu thử.
 */
static void test_transaction_errors(void)
{
    BankFilter f=filter(); BankGroupPage page={0}; BankGroupDetail group={0};
    OK(database_begin_immediate(services.db)); sql("UPDATE question_groups SET transcript='caller' WHERE id=20;");
    EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INVALID_STATE);
    EXPECT(service_bank_get_group(&services,&admin,20,now,&group,NULL),APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db) && scalar("SELECT transcript='caller' FROM question_groups WHERE id=20"));
    OK(database_rollback(services.db));
    assert(sqlite3_set_authorizer(services.db,deny_commit,NULL)==SQLITE_OK);
    EXPECT(service_bank_list_groups(&services,&admin,&f,now,&page,NULL),APP_INTERNAL_ERROR);
    EXPECT(service_bank_get_group(&services,&admin,50,now,&group,NULL),APP_INTERNAL_ERROR);
    assert(sqlite3_get_autocommit(services.db) && !page.items && !group.instructions.json.data);
    assert(sqlite3_set_authorizer(services.db,NULL,NULL)==SQLITE_OK);
    sql("DROP VIEW bank_ready_groups;"); AppError error={0};
    EXPECT(service_bank_get_group(&services,&admin,50,now,&group,&error),APP_INTERNAL_ERROR);
    assert(!group.instructions.json.data && error.message && !strstr(error.message,"SELECT"));
}

/**
 * @brief Đặt <code>transcript</code>.
 * @param[in] text Chuỗi hoặc dãy byte đoạn chữ do bên gọi cung cấp.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 */
static void set_transcript(const char *text, size_t length)
{
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,"UPDATE question_groups SET transcript=? WHERE id=20",-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_bind_text64(stmt,1,text,length,SQLITE_TRANSIENT,SQLITE_UTF8)==SQLITE_OK);
    assert(sqlite3_step(stmt)==SQLITE_DONE); sqlite3_finalize(stmt);
}

/**
 * @brief Kiểm chứng <code>actual</code> khung bản tin <code>boundary</code> bằng dữ liệu thử.
 */
static void test_actual_frame_boundary(void)
{
    EventBatch events={0}; ProtocolResponse response={0}; ProtocolRequest req=request(ACTION_BANK_GET_GROUP,"{\"group_id\":20}");
    set_transcript("",0); OK(handle_bank_get_group(&services,&admin,&req,now,&response,&events,NULL));
    OwnedBytes bytes={0}; OK(protocol_response_encode(&response,&bytes,NULL));
    size_t size=NQ_MAX_FRAME_BYTES-bytes.length; owned_bytes_free(&bytes); protocol_response_free(&response);
    char *text=malloc(size+2); assert(text); memset(text,'a',size+1); text[size+1]=0;
    set_transcript(text,size); OK(handle_bank_get_group(&services,&admin,&req,now,&response,&events,NULL));
    OK(protocol_response_encode(&response,&bytes,NULL)); assert(bytes.length==NQ_MAX_FRAME_BYTES);
    owned_bytes_free(&bytes); protocol_response_free(&response);
    memset(req.request_id,'a',NQ_MAX_REQUEST_ID_BYTES); req.request_id[NQ_MAX_REQUEST_ID_BYTES]=0;
    EXPECT(handle_bank_get_group(&services,&admin,&req,now,&response,&events,NULL),APP_PAYLOAD_TOO_LARGE);
    assert(!response.payload); strcpy(req.request_id,"bank_groups_1");
    set_transcript(text,size+1); EXPECT(handle_bank_get_group(&services,&admin,&req,now,&response,&events,NULL),APP_PAYLOAD_TOO_LARGE);
    memset(text,'"',size); set_transcript(text,size);
    EXPECT(handle_bank_get_group(&services,&admin,&req,now,&response,&events,NULL),APP_PAYLOAD_TOO_LARGE);
    assert(!response.payload && !events.count); free(text); protocol_request_free(&req);
}

/**
 * @brief Kiểm chứng <code>large</code> <code>or</code> không hợp lệ nơi lưu trữ bằng dữ liệu
 *   thử.
 */
static void test_large_or_invalid_storage(void)
{
    /* Kho import có JSON rất nhiều whitespace nhưng wire nhỏ vẫn đọc được. */
    char *text=malloc(NQ_MAX_FRAME_BYTES+64); assert(text); memset(text,' ',NQ_MAX_FRAME_BYTES);
    strcpy(text+NQ_MAX_FRAME_BYTES,"{\"blocks\":[]}");
    sqlite3_stmt *stmt=NULL; assert(sqlite3_prepare_v2(services.db,"UPDATE question_groups SET instructions_json=? WHERE id=20",-1,&stmt,NULL)==SQLITE_OK);
    assert(sqlite3_bind_text(stmt,1,text,-1,SQLITE_TRANSIENT)==SQLITE_OK); assert(sqlite3_step(stmt)==SQLITE_DONE); sqlite3_finalize(stmt); free(text);
    BankGroupDetail group={0}; OK(service_bank_get_group(&services,&admin,20,now,&group,NULL));
    assert(!strcmp(group.instructions.json.data,"{\"blocks\":[]}")); bank_group_detail_free(&group);
    sql("UPDATE question_groups SET transcript=CAST(X'FF' AS TEXT) WHERE id=20;");
    EXPECT(service_bank_get_group(&services,&admin,20,now,&group,NULL),APP_INTERNAL_ERROR); assert(!group.instructions.json.data);
    sql("UPDATE question_groups SET transcript=NULL,instructions_json='{\"blocks\":[],\"blocks\":[]}' WHERE id=20;");
    EXPECT(service_bank_get_group(&services,&admin,20,now,&group,NULL),APP_INTERNAL_ERROR);
    sql("UPDATE question_groups SET instructions_json='{\"blocks\":[]}' WHERE id=20;"
        "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n WHERE x<20000) "
        "INSERT INTO stimuli(group_id,position,content_json) SELECT 20,x,'{\"blocks\":[{\"type\":\"text\",\"text\":\"x\"}]}' FROM n;");
    EXPECT(service_bank_get_group(&services,&admin,20,now,&group,NULL),APP_PAYLOAD_TOO_LARGE); assert(!group.stimuli && !group.instructions.json.data);
}

/**
 * @brief Kiểm chứng <code>busy</code> <code>and</code> bản dữ liệu cố định bằng dữ liệu thử.
 */
static void test_busy_and_snapshot(void)
{
    char path[]="/tmp/nihonquiz-bank-groups-XXXXXX"; int fd=mkstemp(path); assert(fd>=0); close(fd);
    sqlite3 *file=NULL,*other=NULL; assert(sqlite3_open(path,&file)==SQLITE_OK);
    sqlite3_backup *backup=sqlite3_backup_init(file,"main",services.db,"main"); assert(backup);
    assert(sqlite3_backup_step(backup,-1)==SQLITE_DONE && sqlite3_backup_finish(backup)==SQLITE_OK);
    assert(sqlite3_open(path,&other)==SQLITE_OK); ServiceContext target=services; target.db=file;
    sql_db(other,"BEGIN EXCLUSIVE;"); BankGroupDetail group={0}; BankGroupPage page={0}; BankFilter f=filter();
    EXPECT(service_bank_get_group(&target,&admin,50,now,&group,NULL),APP_SERVER_BUSY);
    EXPECT(service_bank_list_groups(&target,&admin,&f,now,&page,NULL),APP_SERVER_BUSY);
    assert(!group.instructions.json.data && !page.items && sqlite3_get_autocommit(file)); sql_db(other,"ROLLBACK;");
    sql_db(file,"PRAGMA journal_mode=WAL;"); OK(database_begin_read(file));
    bool referenced=false; OK(repo_bank_group_is_referenced_tx(file,50,&referenced,NULL));
    sql_db(other,"UPDATE question_groups SET transcript='other connection' WHERE id=50; UPDATE questions SET difficulty=2 WHERE id=501;"
        "INSERT INTO topics(id,name) VALUES(999,'Topic mới sau snapshot');");
    f.topic_id=(NullableInt){true,999};
    EXPECT(repo_bank_list_groups_tx(file,&f,&page,NULL),APP_INVALID_PAYLOAD);
    assert(!page.items && !sqlite3_get_autocommit(file));
    OK(repo_bank_get_group_tx(file,50,&group,NULL));
    assert(group.transcript.data && !group.transcript.length && group.questions[1].difficulty==5);
    bank_group_detail_free(&group); OK(database_commit(file));
    OK(service_bank_list_groups(&target,&admin,&f,now,&page,NULL));
    assert(!page.count && !page.has_more); bank_group_page_free(&page);
    OK(service_bank_get_group(&target,&admin,50,now,&group,NULL));
    assert(!strcmp(group.transcript.data,"other connection") && group.questions[1].difficulty==2); bank_group_detail_free(&group);
    assert(sqlite3_close(other)==SQLITE_OK && sqlite3_close(file)==SQLITE_OK); assert(!unlink(path));
}

/**
 * @brief VM budget catches whole-bank readiness scans without depending on machine timing.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return Giá trị số đã tính cho số mục <code>vm</code> <code>work</code>.
 */
static int count_vm_work(void *value)
{
    int *ticks=value;
    return ++*ticks > 5000;
}

/**
 * @brief Tính hoặc chuyển <code>record</code> <code>vm</code> <code>work</code> dùng trong
 *   bank_groups_test.
 * @param[in] value Giá trị <code>value</code> do bên gọi truyền vào.
 * @return Giá trị số đã tính cho <code>record</code> <code>vm</code> <code>work</code>.
 */
static int record_vm_work(void *value) { ++*(int *)value; return 0; }

/**
 * @brief Kiểm chứng trang dữ liệu điều kiện sẵn sàng <code>is</code> <code>bounded</code>
 *   <code>to</code> trang dữ liệu bằng dữ liệu thử.
 */
static void test_page_readiness_is_bounded_to_page(void)
{
    sql("BEGIN IMMEDIATE;"
        "WITH RECURSIVE n(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM n WHERE x<1000) "
        "INSERT INTO question_groups(id,is_active) SELECT 10000+x,1 FROM n;"
        "INSERT INTO questions(id,group_id,position,topic_id,difficulty,prompt_json,correct_option_position,is_active) "
        "SELECT id+10000,id,1,1,1,'{\"blocks\":[{\"type\":\"text\",\"text\":\"Question\"}]}',1,1 "
        "FROM question_groups WHERE id>10000;"
        "INSERT INTO question_options(question_id,position,content_json) "
        "SELECT id,1,'{\"blocks\":[{\"type\":\"text\",\"text\":\"A\"}]}' FROM questions WHERE id>20000;"
        "INSERT INTO question_options(question_id,position,content_json) "
        "SELECT id,2,'{\"blocks\":[{\"type\":\"text\",\"text\":\"B\"}]}' FROM questions WHERE id>20000;COMMIT;");
    int ticks=0;
    sqlite3_progress_handler(services.db,100,count_vm_work,&ticks);
    BankFilter f=filter(); f.page.limit=12;
    BankGroupPage page={0};
    AppErrorCode code=service_bank_list_groups(&services,&admin,&f,now,&page,NULL);
    if(code!=APP_OK) fprintf(stderr,"Page readiness VM ticks: %d\n",ticks);
    OK(code);
    assert(page.count==12 && page.has_more && page.items[0].id==11000);
    for(size_t i=0;i<page.count;++i) {
        assert(page.items[i].question_count==1 && page.items[i].readiness.eligible_now);
        assert(page.items[i].readiness.jlpt_options_valid.has_value && !page.items[i].readiness.jlpt_options_valid.value);
    }
    bank_group_page_free(&page);
    ticks=0;f.entry_kind=BANK_ENTRY_SINGLE;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(page.count==12&&page.has_more&&page.items[0].id==11000);bank_group_page_free(&page);
    ticks=0;f.entry_kind=BANK_ENTRY_GROUP;
    OK(service_bank_list_groups(&services,&admin,&f,now,&page,NULL));
    assert(page.count==5&&!page.has_more&&contains(&page,90)&&contains(&page,80));bank_group_page_free(&page);
    ticks=0;
    OK(database_begin_read(services.db));
    BankGroupSummary summary={0}; BankReadiness readiness={0};
    OK(repo_bank_get_group_summary_tx(services.db,11000,&summary,NULL));
    OK(repo_bank_get_group_readiness_tx(services.db,11000,&readiness,NULL));
    assert(summary.readiness.eligible_now && readiness.eligible_now);
    OK(database_commit(services.db));
    sqlite3_progress_handler(services.db,0,NULL,NULL);

    /* A star prompt exercises the expensive reference/JSON checks, unlike the
     * plain custom questions above. Keep the same large unrelated bank. */
    sql("BEGIN IMMEDIATE;INSERT INTO question_groups(id,is_active) VALUES(11001,1);"
        "INSERT INTO questions(id,group_id,position,topic_id,difficulty,jlpt_level,question_type,target_ref_id,prompt_json,correct_option_position,is_active) "
        "VALUES(21001,11001,1,1,1,'N5','sentence_composition','star',"
        "json_object('blocks',json_array(json_object('type','blank','id','a'),json_object('type','star','id','star'),"
        "json_object('type','blank','id','b'),json_object('type','blank','id','c'))),1,1);"
        "INSERT INTO question_options(question_id,position,content_json) VALUES"
        "(21001,1,'{\"blocks\":[{\"type\":\"text\",\"text\":\"A\"}]}'),"
        "(21001,2,'{\"blocks\":[{\"type\":\"text\",\"text\":\"B\"}]}'),"
        "(21001,3,'{\"blocks\":[{\"type\":\"text\",\"text\":\"C\"}]}'),"
        "(21001,4,'{\"blocks\":[{\"type\":\"text\",\"text\":\"D\"}]}');COMMIT;");
    OK(database_begin_read(services.db));
    sqlite3_stmt *reference=NULL;
    assert(sqlite3_prepare_v2(services.db,"SELECT jlpt_options_valid FROM bank_ready_groups WHERE group_id=11001",-1,&reference,NULL)==SQLITE_OK);
    assert(sqlite3_step(reference)==SQLITE_ROW&&sqlite3_column_int(reference,0)==1);
    const int reference_work=sqlite3_stmt_status(reference,SQLITE_STMTSTATUS_VM_STEP,0);
    sqlite3_finalize(reference);
    /* Allow orchestration overhead, but reject evaluating the canonical view twice. */
    for(int summary_read=0;summary_read<2;++summary_read){
        ticks=0;sqlite3_progress_handler(services.db,100,record_vm_work,&ticks);
        if(summary_read){OK(repo_bank_get_group_summary_tx(services.db,11001,&summary,NULL));readiness=summary.readiness;}
        else OK(repo_bank_get_group_readiness_tx(services.db,11001,&readiness,NULL));
        sqlite3_progress_handler(services.db,0,NULL,NULL);
        assert(readiness.eligible_now&&readiness.jlpt_options_valid.has_value&&readiness.jlpt_options_valid.value);
        assert(ticks*100<=reference_work+reference_work/3+5000);
    }
    OK(database_commit(services.db));
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    assert(sodium_init()>=0);
    void (*const tests[])(void)={test_repository_contract,test_pagination,test_summary_question_difficulty,test_filters,test_missing_topic_filter,test_entry_kind_filters,test_readiness,test_detail_and_ownership,test_array_growth,
        test_referenced_waiting_snapshot,test_permissions,test_handler_wire,test_bad_payloads,test_transaction_errors,
        test_actual_frame_boundary,test_large_or_invalid_storage,test_busy_and_snapshot,test_page_readiness_is_bounded_to_page};
    for(size_t i=0;i<sizeof tests/sizeof *tests;++i) { setup(); tests[i](); teardown(); }
    puts("T09.2.3: 18 groups, separate question/group difficulty, entry-kind paging/catalog, bounded page readiness, full bank reads, filters, admin permissions, frame boundaries, ownership, rollback and snapshots OK");
    return 0;
}
