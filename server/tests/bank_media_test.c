#define _POSIX_C_SOURCE 200809L
/* T09.2.6 - Đinh Văn Phạm Việt: metadata/preview/upload trên DB v6 và thư mục /tmp riêng. */
#include "question_bank.h"
#include "database.h"
#include "clock.h"
#include "service_context.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define EXPECT(call, expected) do { AppErrorCode got=(call); if(got!=(expected)) { \
    fprintf(stderr,"line %d: expected %d got %d\n",__LINE__,expected,got); } assert(got==(expected)); } while(0)
#define OK(call) EXPECT(call,APP_OK)
#define SV(text) ((StringView){(text),strlen(text)})
static ServiceContext services;
static ServerConfig config;
static RequestContext admin, other, user, anonymous;
static BankUploadRegistry *registry;
static char root[96];
static int64_t now;
static int fail_write, fail_sync, fail_link, fail_unlink, write_calls;
static int read_calls, fail_read_call, fail_read_mode, short_reads;
static int fail_root_sync, root_sync_calls;
ssize_t __real_pwrite64(int, const void *, size_t, off_t);
ssize_t __real_pread64(int, void *, size_t, off_t);
int __real_fsync(int);
int __real_linkat(int, const char *, int, const char *, int);
int __real_unlinkat(int, const char *, int);
/**
 * @brief Thay <code>pread64()</code> trong bài test để điều khiển hoặc quan sát lời gọi thật.
 * @param[in] fd Descriptor socket hoặc tệp đang mở do hệ điều hành cấp.
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @param[in] offset Vị trí bắt đầu đọc hoặc ghi, tính từ đầu dữ liệu liên quan.
 * @return Giá trị đã tìm hoặc tính được; -1 ở nhánh không tìm thấy hoặc phép tính thất bại.
 */
ssize_t __wrap_pread64(int fd, void *bytes, size_t length, off_t offset)
{
    ++read_calls;
    if (fail_read_call && read_calls==fail_read_call) {
        if (fail_read_mode==1) return 0;
        errno=fail_read_mode==2 ? EINTR : EIO; return -1;
    }
    if (short_reads && length>5) length=5;
    return __real_pread64(fd,bytes,length,offset);
}
/**
 * @brief Thay <code>pwrite64()</code> trong bài test để điều khiển hoặc quan sát lời gọi
 *   thật.
 * @param[in] fd Descriptor socket hoặc tệp đang mở do hệ điều hành cấp.
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @param[in] offset Vị trí bắt đầu đọc hoặc ghi, tính từ đầu dữ liệu liên quan.
 * @return Giá trị đã tìm hoặc tính được; -1 ở nhánh không tìm thấy hoặc phép tính thất bại.
 */
ssize_t __wrap_pwrite64(int fd, const void *bytes, size_t length, off_t offset)
{
    ++write_calls;
    if (fail_write == 3) { fail_write=4; errno=EINTR; return -1; }
    if (fail_write == 1 || (fail_write == 2 && write_calls > 1)) { errno=ENOSPC; return -1; }
    if ((fail_write == 2 || fail_write == 4) && length > 7) length=7;
    return __real_pwrite64(fd,bytes,length,offset);
}
/**
 * @brief Thay <code>fsync()</code> trong bài test để điều khiển hoặc quan sát lời gọi thật.
 * @param[in] fd Descriptor socket hoặc tệp đang mở do hệ điều hành cấp.
 * @return Giá trị đã tìm hoặc tính được; -1 ở nhánh không tìm thấy hoặc phép tính thất bại.
 */
int __wrap_fsync(int fd)
{
    struct stat descriptor, media_root;
    if (!fstat(fd,&descriptor) && S_ISDIR(descriptor.st_mode) && !stat(root,&media_root)
        && descriptor.st_dev==media_root.st_dev && descriptor.st_ino==media_root.st_ino) {
        ++root_sync_calls;
        struct stat temporary, assets;
        assert(!fstatat(fd,".bank-upload",&temporary,AT_SYMLINK_NOFOLLOW) && S_ISDIR(temporary.st_mode));
        assert(!fstatat(fd,"bank-assets",&assets,AT_SYMLINK_NOFOLLOW) && S_ISDIR(assets.st_mode));
        if (fail_root_sync) { errno=EIO; return -1; }
    }
    if (fail_sync && --fail_sync == 0) { errno=EIO; return -1; }
    return __real_fsync(fd);
}
/**
 * @brief Thay <code>linkat()</code> trong bài test để điều khiển hoặc quan sát lời gọi thật.
 * @param[in] from Giá trị <code>from</code> do bên gọi truyền vào.
 * @param[in] source Chuỗi hoặc dãy byte <code>source</code> do bên gọi cung cấp.
 * @param[in] to Giá trị <code>to</code> do bên gọi truyền vào.
 * @param[in] target Chuỗi hoặc dãy byte <code>target</code> do bên gọi cung cấp.
 * @param[in] flags Giá trị <code>flags</code> do bên gọi truyền vào.
 * @return Giá trị đã tìm hoặc tính được; -1 ở nhánh không tìm thấy hoặc phép tính thất bại.
 */
int __wrap_linkat(int from, const char *source, int to, const char *target, int flags)
{
    if (fail_link == 1) { errno=ENOSPC; return -1; }
    int result=__real_linkat(from,source,to,target,flags);
    if (fail_link == 2 && !result) _exit(0);
    return result;
}
/**
 * @brief Thay <code>unlinkat()</code> trong bài test để điều khiển hoặc quan sát lời gọi
 *   thật.
 * @param[in] directory Giá trị thư mục do bên gọi truyền vào.
 * @param[in] name Tên của đối tượng đang đọc hoặc ghi trong thao tác này.
 * @param[in] flags Giá trị <code>flags</code> do bên gọi truyền vào.
 * @return Giá trị đã tìm hoặc tính được; -1 ở nhánh không tìm thấy hoặc phép tính thất bại.
 */
int __wrap_unlinkat(int directory,const char *name,int flags)
{
    if(fail_unlink) { errno=EACCES; return -1; }
    return __real_unlinkat(directory,name,flags);
}

/**
 * @brief Tính hoặc chuyển SQLite cơ sở dữ liệu dùng trong bank_media_test.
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
 * @brief Tính hoặc chuyển SQLite dùng trong bank_media_test.
 * @param[in] query Chuỗi SQL sắp được chuẩn bị và gắn tham số.
 */
static void sql(const char *query) { sql_db(services.db,query); }
/**
 * @brief Tính hoặc chuyển <code>scalar</code> dùng trong bank_media_test.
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
 * @brief Tính hoặc chuyển <code>file</code> <code>bytes</code> dùng trong bank_media_test.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 * @param[out] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 * @return Con trỏ đến vùng nhớ mới khi cấp phát được; NULL nếu không tạo được kết quả.
 */
static unsigned char *file_bytes(const char *path,size_t *length)
{
    FILE *file=fopen(path,"rb"); assert(file && !fseek(file,0,SEEK_END)); long size=ftell(file); assert(size>0); rewind(file);
    unsigned char *bytes=calloc((size_t)size+1,1); assert(bytes && fread(bytes,1,(size_t)size,file)==(size_t)size);
    fclose(file); *length=(size_t)size; return bytes;
}
/**
 * @brief Tính hoặc chuyển <code>load</code> dùng trong bank_media_test.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 */
static void load(const char *path) { size_t size; unsigned char *text=file_bytes(path,&size); sql((char *)text); free(text); }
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
    services=(ServiceContext){0}; config=(ServerConfig){0}; registry=NULL;
    assert(sqlite3_open(":memory:",&services.db)==SQLITE_OK); load("../build/test-schema.sql"); load("../sql/demo.sql");
    sql("UPDATE users SET role='admin' WHERE id=1"); now=clock_unix_seconds();
    OK(session_registry_create(&services.sessions,NULL));
    admin=(RequestContext){.connection={1,1},.hello_complete=true}; other=(RequestContext){.connection={2,1},.hello_complete=true};
    user=(RequestContext){.connection={3,1},.hello_complete=true}; anonymous=(RequestContext){.connection={4,1},.hello_complete=true};
    bind_user(1,&admin); bind_user(1,&other); bind_user(2,&user);
    strcpy(root,"/tmp/nihonquiz-bank-media-XXXXXX"); assert(mkdtemp(root));
    config.media_root=(OwnedString){root,strlen(root)}; services.config=&config;
    OK(bank_upload_registry_create(&NQ_BANK_UPLOAD_DEFAULT_LIMITS,&registry,NULL)); services.bank_uploads=registry;
    fail_write=fail_sync=fail_link=fail_unlink=write_calls=0;
    read_calls=fail_read_call=fail_read_mode=short_reads=0;
    fail_root_sync=root_sync_calls=0;
}
/**
 * @brief Tính hoặc chuyển đường dẫn <code>to</code> dùng trong bank_media_test.
 * @param[out] out Ô của bên gọi nhận kết quả của thao tác này.
 * @param[in] capacity Sức chứa tối đa mà lượt này được phép dùng.
 * @param[in] directory Chuỗi hoặc dãy byte thư mục do bên gọi cung cấp.
 * @param[in] name Tên của đối tượng đang đọc hoặc ghi trong thao tác này.
 */
static void path_to(char *out,size_t capacity,const char *directory,const char *name)
{ int n=snprintf(out,capacity,"%s/%s%s%s",root,directory,*name?"/":"",name); assert(n>0 && (size_t)n<capacity); }
/**
 * @brief Tính hoặc chuyển <code>file</code> số mục dùng trong bank_media_test.
 * @param[in] directory Chuỗi hoặc dãy byte thư mục do bên gọi cung cấp.
 * @return Giá trị số đã tính cho <code>file</code> số mục.
 */
static size_t file_count(const char *directory)
{
    char path[256]; path_to(path,sizeof path,directory,""); DIR *dir=opendir(path); if(!dir) { assert(errno==ENOENT); return 0; }
    size_t count=0; struct dirent *entry;
    while((entry=readdir(dir))) if(strcmp(entry->d_name,".") && strcmp(entry->d_name,"..")) ++count;
    closedir(dir); return count;
}
/**
 * @brief Tính hoặc chuyển <code>clean</code> thư mục dùng trong bank_media_test.
 * @param[in] directory Chuỗi hoặc dãy byte thư mục do bên gọi cung cấp.
 */
static void clean_directory(const char *directory)
{
    char path[256]; path_to(path,sizeof path,directory,""); DIR *dir=opendir(path);
    if(!dir) { assert(errno==ENOENT); return; }
    struct dirent *entry;
    while((entry=readdir(dir))) if(strcmp(entry->d_name,".") && strcmp(entry->d_name,"..")) {
        char file[512]; path_to(file,sizeof file,directory,entry->d_name); assert(!unlink(file));
    }
    closedir(dir); assert(!rmdir(path));
}
/**
 * @brief Tính hoặc chuyển <code>teardown</code> dùng trong bank_media_test.
 */
static void teardown(void)
{
    bank_upload_registry_destroy(&registry); bank_upload_registry_destroy(&registry);
    assert(!file_count(".bank-upload"));
    clean_directory(".bank-upload"); clean_directory("bank-assets"); assert(!rmdir(root));
    assert(sqlite3_get_autocommit(services.db) && !sqlite3_next_stmt(services.db,NULL));
    session_registry_destroy(&services.sessions); assert(sqlite3_close(services.db)==SQLITE_OK);
}
/**
 * @brief Bắt đầu lượt tải tệp lên.
 * @param[in] kind Giá trị <code>kind</code> do bên gọi truyền vào.
 * @param[in] mime Chuỗi hoặc dãy byte kiểu MIME do bên gọi cung cấp.
 * @param[in] size Số byte của đối tượng hoặc vùng dữ liệu được truyền vào.
 * @return Giá trị kiểu <code>BankUploadState</code> tương ứng với kết quả xử lý.
 */
static BankUploadState begin_upload(AssetKind kind,const char *mime,int64_t size)
{
    BankUploadInput input={kind,SV(mime),size}; BankUploadState out={0};
    OK(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,NULL));
    assert(out.upload_id.length==64 && out.next_offset==0 && out.byte_size==size && out.expires_at==now+120);
    return out;
}
/**
 * @brief Gửi <code>bytes</code>.
 * @param[in] state Giá trị <code>state</code> do bên gọi truyền vào.
 * @param[in] bytes Địa chỉ dãy byte đã nhận; chỉ đọc đúng số byte do tham số độ dài cho biết.
 * @param[in] length Số byte nội dung thực tế, không phải sức chứa của vùng nhớ.
 */
static void send_bytes(const BankUploadState *state,const unsigned char *bytes,size_t length)
{
    size_t offset=0;
    while(offset<length) {
        size_t count=length-offset<49152?length-offset:49152;
        BankUploadState next={0}; OK(service_bank_upload_chunk(&services,&admin,registry,
            (StringView){state->upload_id.data,state->upload_id.length},(int64_t)offset,bytes+offset,count,now,&next,NULL));
        assert(next.next_offset==(int64_t)(offset+count)); bank_upload_state_free(&next); offset+=count;
    }
}
/**
 * @brief Tính hoặc chuyển lượt tải tệp lên <code>file</code> dùng trong bank_media_test.
 * @param[in] path Chuỗi hoặc dãy byte đường dẫn do bên gọi cung cấp.
 * @param[in] kind Giá trị <code>kind</code> do bên gọi truyền vào.
 * @param[in] mime Chuỗi hoặc dãy byte kiểu MIME do bên gọi cung cấp.
 * @return Giá trị kiểu <code>AssetMetadata</code> tương ứng với kết quả xử lý.
 */
static AssetMetadata upload_file(const char *path,AssetKind kind,const char *mime)
{
    size_t length; unsigned char *bytes=file_bytes(path,&length); BankUploadState state=begin_upload(kind,mime,(int64_t)length);
    send_bytes(&state,bytes,length); AssetMetadata out={0};
    OK(service_bank_upload_finish(&services,&admin,registry,(StringView){state.upload_id.data,state.upload_id.length},now,&out,NULL));
    unsigned char hash[32]; char hex[65]; crypto_hash_sha256(hash,bytes,(unsigned long long)length);
    sodium_bin2hex(hex,sizeof hex,hash,sizeof hash); assert(!strcmp(hex,out.sha256) && out.byte_size==(int64_t)length);
    AssetMetadata again={0}; EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&again,NULL),APP_INVALID_STATE);
    bank_upload_state_free(&state); free(bytes); return out;
}

/**
 * @brief Kiểm chứng <code>roundtrip</code> <code>and</code> <code>versions</code> bằng dữ
 *   liệu thử.
 */
static void test_roundtrip_and_versions(void)
{
    AssetMetadata png=upload_file("../sql/demo-assets/library-hours-v1.png",ASSET_IMAGE,"image/png");
    AssetMetadata png2=upload_file("../sql/demo-assets/library-hours-v1.png",ASSET_IMAGE,"image/png");
    AssetMetadata wav=upload_file("../sql/demo-assets/quick-response-v1.wav",ASSET_AUDIO,"audio/wav");
    assert(strcmp(png.id.data,png2.id.data) && !strcmp(png.sha256,png2.sha256));
    assert(file_count("bank-assets")==3 && !file_count(".bank-upload") && scalar("SELECT count(*) FROM assets")==5);
    size_t length; unsigned char *original=file_bytes("../sql/demo-assets/library-hours-v1.png",&length);
    unsigned char *combined=calloc(length,1); assert(combined); size_t offset=0;
    do {
        BankAssetChunkInput input={SV(png.id.data),(int64_t)offset,19}; BankAssetChunk chunk={0};
        OK(service_bank_get_asset_chunk(&services,&admin,&input,now,&chunk,NULL));
        size_t decoded=0; assert(!sodium_base642bin(combined+offset,length-offset,chunk.data_base64.data,chunk.data_base64.length,
            NULL,&decoded,NULL,sodium_base64_VARIANT_ORIGINAL));
        assert(chunk.offset==(int64_t)offset && chunk.byte_size==(int64_t)length); offset+=decoded;
        bool done=chunk.eof; bank_asset_chunk_free(&chunk); if(done) break;
    } while(offset<length);
    assert(offset==length && !memcmp(original,combined,length)); free(original); free(combined);
    BankAssetChunkInput eof={SV(png.id.data),png.byte_size,49152}; BankAssetChunk chunk={0};
    OK(service_bank_get_asset_chunk(&services,&admin,&eof,now,&chunk,NULL)); assert(chunk.eof && chunk.data_base64.length==0); bank_asset_chunk_free(&chunk);
    ++eof.offset; EXPECT(service_bank_get_asset_chunk(&services,&admin,&eof,now,&chunk,NULL),APP_INVALID_PAYLOAD);
    sql("CREATE TEMP TABLE old_snapshots AS SELECT * FROM exam_snapshots");
    assert(sqlite3_exec(services.db,"UPDATE assets SET byte_size=1",NULL,NULL,NULL)==SQLITE_CONSTRAINT);
    assert(sqlite3_exec(services.db,"DELETE FROM assets",NULL,NULL,NULL)==SQLITE_CONSTRAINT);
    assert(!scalar("SELECT count(*) FROM (SELECT * FROM exam_snapshots EXCEPT SELECT * FROM old_snapshots)"));
    bank_upload_registry_destroy(&registry); assert(file_count("bank-assets")==3);
    eof.offset=0; OK(service_bank_get_asset_chunk(&services,&admin,&eof,now,&chunk,NULL)); bank_asset_chunk_free(&chunk);
    asset_metadata_free(&png); asset_metadata_free(&png2); asset_metadata_free(&wav);
}

/**
 * @brief Lỗi đồng bộ media_root chặn BEGIN cả khi thư mục mới tạo lẫn đã còn lại từ lần lỗi
 *   trước.
 */
static void test_media_root_sync_failure(void)
{
    BankUploadInput input={ASSET_IMAGE,SV("image/png"),12};
    fail_root_sync=1;
    for (int attempt=1; attempt<=3; ++attempt) {
        BankUploadState out={0}; AppError error={0};
        EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,&error),APP_INTERNAL_ERROR);
        assert(error.code==APP_INTERNAL_ERROR && root_sync_calls==attempt);
        assert(!out.upload_id.data && !out.next_offset && !out.byte_size && !out.expires_at);
        assert(!file_count(".bank-upload") && !file_count("bank-assets"));
        assert(scalar("SELECT count(*) FROM assets")==2);
        assert(sqlite3_get_autocommit(services.db) && !sqlite3_next_stmt(services.db,NULL));
        bank_upload_state_free(&out);
    }
    /* Thư mục đã tồn tại vẫn phải fsync lại; sau lỗi slot còn dùng được và FINISH tạo metadata đúng. */
    fail_root_sync=0;
    AssetMetadata asset=upload_file("../sql/demo-assets/library-hours-v1.png",ASSET_IMAGE,"image/png");
    assert(root_sync_calls==4 && scalar("SELECT count(*) FROM assets")==3);
    assert(!file_count(".bank-upload") && file_count("bank-assets")==1);
    asset_metadata_free(&asset);
}

/**
 * @brief Kiểm chứng <code>pagination</code> <code>and</code> <code>repository</code> bằng dữ
 *   liệu thử.
 */
static void test_pagination_and_repository(void)
{
    BankAssetPage page={0}; Pagination one={1,0}; AssetAccess access={0};
    EXPECT(repo_bank_list_assets_tx(services.db,&one,&page,NULL),APP_INVALID_STATE);
    OK(service_bank_list_assets(&services,&admin,&one,now,&page,NULL)); assert(page.count==1 && page.has_more);
    OwnedString first=page.items[0].id; page.items[0].id=(OwnedString){0}; bank_asset_page_free(&page);
    one.offset=1; OK(service_bank_list_assets(&services,&admin,&one,now,&page,NULL)); assert(page.count==1 && !page.has_more);
    assert(strcmp(first.data,page.items[0].id.data)); bank_asset_page_free(&page); owned_string_free(&first);
    one.offset=NQ_MAX_SAFE_INTEGER; OK(service_bank_list_assets(&services,&admin,&one,now,&page,NULL)); assert(!page.count); bank_asset_page_free(&page);
    OK(database_begin_immediate(services.db));
    OK(repo_bank_find_asset_tx(services.db,SV("demo-quick-v1"),&access,NULL));
    AssetMetadata duplicate={0}; EXPECT(repo_bank_insert_asset_tx(services.db,&access,&duplicate,NULL),APP_INVALID_PAYLOAD);
    asset_access_free(&access);
    EXPECT(repo_bank_find_asset_tx(services.db,SV("missing"),&access,NULL),APP_ASSET_NOT_FOUND); OK(database_rollback(services.db));
    one=(Pagination){0,0}; EXPECT(service_bank_list_assets(&services,&admin,&one,now,&page,NULL),APP_INVALID_PAYLOAD);
    one=(Pagination){101,0}; EXPECT(service_bank_list_assets(&services,&admin,&one,now,&page,NULL),APP_INVALID_PAYLOAD);
    /* Hai ID lớn đều hợp lệ riêng lẻ; trang tự rút gọn và không bỏ mất dòng tiếp theo. */
    sql("INSERT INTO assets SELECT 'a'||replace(hex(zeroblob(300000)),'0','x'),'image','large-a','image/png',sha256,byte_size FROM assets LIMIT 1;"
        "INSERT INTO assets SELECT 'b'||replace(hex(zeroblob(300000)),'0','x'),'image','large-b','image/png',sha256,byte_size FROM assets LIMIT 1;");
    one=(Pagination){100,0}; OK(service_bank_list_assets(&services,&admin,&one,now,&page,NULL)); assert(page.count==1 && page.has_more); bank_asset_page_free(&page);
    one.offset=1; OK(service_bank_list_assets(&services,&admin,&one,now,&page,NULL)); assert(page.count==3 && !page.has_more); bank_asset_page_free(&page);
}

/**
 * @brief Kiểm chứng <code>permissions</code> <code>and</code> chủ phòng bằng dữ liệu thử.
 */
static void test_permissions_and_owner(void)
{
    BankUploadInput input={ASSET_IMAGE,SV("image/png"),16}; BankUploadState state={0},out={0};
    EXPECT(service_bank_upload_begin(&services,&anonymous,registry,&input,now,&out,NULL),APP_AUTH_REQUIRED);
    EXPECT(service_bank_upload_begin(&services,&user,registry,&input,now,&out,NULL),APP_FORBIDDEN);
    BankAssetPage page={0}; Pagination p={10,0};
    EXPECT(service_bank_list_assets(&services,&user,&p,now,&page,NULL),APP_FORBIDDEN);
    BankAssetChunk chunk={0}; BankAssetChunkInput preview={SV("missing"),0,16};
    EXPECT(service_bank_get_asset_chunk(&services,&anonymous,&preview,now,&chunk,NULL),APP_AUTH_REQUIRED);
    state=begin_upload(ASSET_IMAGE,"image/png",16); StringView id=SV(state.upload_id.data);
    unsigned char data[16]={0}; AssetMetadata metadata={0};
    EXPECT(service_bank_upload_chunk(&services,&other,registry,id,0,data,16,now,&out,NULL),APP_FORBIDDEN);
    EXPECT(service_bank_upload_finish(&services,&other,registry,id,now,&metadata,NULL),APP_FORBIDDEN);
    EXPECT(service_bank_upload_abort(&services,&other,registry,id,now,NULL),APP_FORBIDDEN);
    sql("UPDATE users SET role='user' WHERE id=1");
    EXPECT(service_bank_upload_abort(&services,&admin,registry,id,now,NULL),APP_FORBIDDEN);
    sql("UPDATE users SET role='admin' WHERE id=1");
    RequestContext stale=admin; ++stale.connection.generation;
    EXPECT(service_bank_upload_abort(&services,&stale,registry,id,now,NULL),APP_INVALID_SESSION);
    EXPECT(service_bank_upload_abort(&services,&admin,registry,id,now+86400,NULL),APP_INVALID_SESSION);
    sql("UPDATE user_sessions SET revoked_at=created_at WHERE user_id=1");
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,id,0,data,16,now,&out,NULL),APP_INVALID_SESSION);
    assert(!out.upload_id.data && !metadata.id.data && file_count(".bank-upload")==1);
    bank_upload_expire(registry,now+120); assert(!file_count(".bank-upload")); bank_upload_state_free(&state);
}

/**
 * @brief Kiểm chứng <code>limits</code> <code>offsets</code> <code>and</code>
 *   <code>expiry</code> bằng dữ liệu thử.
 */
static void test_limits_offsets_and_expiry(void)
{
    BankUploadInput input={ASSET_AUDIO,SV("audio/wav"),104857601}; BankUploadState out={0};
    EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,NULL),APP_PAYLOAD_TOO_LARGE);
    input.byte_size=0; EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,NULL),APP_INVALID_PAYLOAD);
    input.byte_size=104857600; OK(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,NULL));
    BankUploadState second=begin_upload(ASSET_AUDIO,"audio/wav",12),third={0};
    EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,now,&third,NULL),APP_SERVER_BUSY);
    OK(service_bank_upload_abort(&services,&admin,registry,SV(out.upload_id.data),now,NULL)); bank_upload_state_free(&out);
    EXPECT(service_bank_upload_abort(&services,&admin,registry,SV("missing"),now,NULL),APP_INVALID_STATE);
    unsigned char data[49153]={0}; StringView id=SV(second.upload_id.data);
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,id,1,data,1,now,&out,NULL),APP_INVALID_PAYLOAD);
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,id,0,data,0,now,&out,NULL),APP_INVALID_PAYLOAD);
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,id,0,data,sizeof data,now,&out,NULL),APP_INVALID_PAYLOAD);
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,id,0,data,13,now,&out,NULL),APP_INVALID_PAYLOAD);
    AssetMetadata metadata={0}; EXPECT(service_bank_upload_finish(&services,&admin,registry,id,now,&metadata,NULL),APP_INVALID_STATE);
    OK(service_bank_upload_chunk(&services,&admin,registry,id,0,data,6,now+119,&out,NULL));
    assert(out.expires_at==now+239); bank_upload_state_free(&out);
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,id,0,data,6,now+120,&out,NULL),APP_INVALID_PAYLOAD);
    bank_upload_expire(registry,now+120); assert(file_count(".bank-upload")==1);
    /* Phiên hợp lệ vẫn không cứu upload hết thời gian chờ. */
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,id,6,data,6,now+239,&out,NULL),APP_INVALID_STATE);
    assert(!file_count(".bank-upload")); bank_upload_state_free(&second);
    input.byte_size=1; input.media_type=SV("image/png");
    EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,NULL),APP_INVALID_PAYLOAD);
    input.kind=ASSET_IMAGE; input.media_type=SV("image/svg+xml");
    EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,NULL),APP_INVALID_PAYLOAD);
    input.media_type=SV("image/png");
    EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,NQ_MAX_SAFE_INTEGER,&out,NULL),APP_INVALID_SESSION);
}

/**
 * @brief Kiểm chứng không hợp lệ kiểu MIME <code>and</code> <code>actual</code> kích thước
 *   bằng dữ liệu thử.
 */
static void test_invalid_mime_and_actual_size(void)
{
    BankUploadState state=begin_upload(ASSET_IMAGE,"image/png",32); unsigned char junk[32]={0}; send_bytes(&state,junk,sizeof junk);
    AssetMetadata out={0}; EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,NULL),APP_INVALID_PAYLOAD);
    assert(!out.id.data && !file_count(".bank-upload") && !file_count("bank-assets")); bank_upload_state_free(&state);
    size_t length; unsigned char *bytes=file_bytes("../sql/demo-assets/library-hours-v1.png",&length);
    state=begin_upload(ASSET_AUDIO,"audio/wav",(int64_t)length); send_bytes(&state,bytes,length);
    EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,NULL),APP_INVALID_PAYLOAD); bank_upload_state_free(&state);
    state=begin_upload(ASSET_IMAGE,"image/png",(int64_t)length); send_bytes(&state,bytes,length);
    char path[256]; path_to(path,sizeof path,".bank-upload",state.upload_id.data); assert(!truncate(path,(off_t)length-1));
    EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,NULL),APP_INVALID_PAYLOAD); bank_upload_state_free(&state);
    assert(scalar("SELECT count(*) FROM assets")==2 && !file_count("bank-assets")); free(bytes);
}

/**
 * @brief Tính hoặc chuyển <code>veto</code> chốt giao dịch dùng trong bank_media_test.
 * @param[in] unused Tham số chung của giao diện. Hàm này bỏ qua.
 * @return Giá trị số đã tính cho <code>veto</code> chốt giao dịch.
 */
static int veto_commit(void *unused) { (void)unused; return 1; }
/**
 * @brief Kiểm chứng <code>file</code> cơ sở dữ liệu <code>failures</code> bằng dữ liệu thử.
 */
static void test_file_db_failures(void)
{
    size_t length; unsigned char *bytes=file_bytes("../sql/demo-assets/library-hours-v1.png",&length);
    for(int mode=0;mode<5;++mode) {
        BankUploadState state=begin_upload(ASSET_IMAGE,"image/png",(int64_t)length); send_bytes(&state,bytes,length);
        if(mode==0) fail_sync=1;
        if(mode==1) fail_link=1;
        if(mode==2) sql("CREATE TRIGGER reject_media BEFORE INSERT ON assets BEGIN SELECT RAISE(ABORT,'private media SQL'); END");
        if(mode==3) sqlite3_commit_hook(services.db,veto_commit,NULL);
        if(mode==4) fail_sync=2;
        AssetMetadata out={0}; AppError error={0};
        EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,&error),APP_INTERNAL_ERROR);
        sqlite3_commit_hook(services.db,NULL,NULL); fail_sync=fail_link=0;
        if(mode==2) sql("DROP TRIGGER reject_media");
        assert(!out.id.data && sqlite3_get_autocommit(services.db) && scalar("SELECT count(*) FROM assets")==2
            && !file_count("bank-assets") && !file_count(".bank-upload"));
        assert(error.message && !strstr(error.message,"private")); bank_upload_state_free(&state);
    }
    BankUploadState state=begin_upload(ASSET_IMAGE,"image/png",(int64_t)length),out={0}; fail_write=1;
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,SV(state.upload_id.data),0,bytes,1,now,&out,NULL),APP_INTERNAL_ERROR);
    fail_write=0; assert(!file_count(".bank-upload") && !out.upload_id.data); bank_upload_state_free(&state); free(bytes);
    AssetMetadata good=upload_file("../sql/demo-assets/library-hours-v1.png",ASSET_IMAGE,"image/png"); asset_metadata_free(&good);
}

/**
 * @brief Kiểm chứng <code>partial</code> ghi <code>and</code> <code>abort</code>
 *   <code>failure</code> bằng dữ liệu thử.
 */
static void test_partial_write_and_abort_failure(void)
{
    size_t length; unsigned char *bytes=file_bytes("../sql/demo-assets/library-hours-v1.png",&length);
    BankUploadState state=begin_upload(ASSET_IMAGE,"image/png",(int64_t)length),out={0};
    fail_write=2; write_calls=0;
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,SV(state.upload_id.data),0,bytes,length,now,&out,NULL),APP_INTERNAL_ERROR);
    assert(write_calls==2 && !out.upload_id.data && !file_count(".bank-upload")); bank_upload_state_free(&state);
    fail_write=3; write_calls=0;
    state=begin_upload(ASSET_IMAGE,"image/png",(int64_t)length); send_bytes(&state,bytes,length);
    assert(write_calls>2); fail_write=0;
    AssetMetadata asset={0}; OK(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&asset,NULL));
    asset_metadata_free(&asset); bank_upload_state_free(&state); free(bytes);
    state=begin_upload(ASSET_AUDIO,"audio/wav",12); fail_unlink=1;
    EXPECT(service_bank_upload_abort(&services,&admin,registry,SV(state.upload_id.data),now,NULL),APP_INTERNAL_ERROR);
    bank_upload_expire(registry,now+120); assert(file_count(".bank-upload")==1);
    unsigned char byte=0;
    EXPECT(service_bank_upload_chunk(&services,&admin,registry,SV(state.upload_id.data),0,&byte,1,now+120,&out,NULL),APP_INVALID_STATE);
    fail_unlink=0; OK(service_bank_upload_abort(&services,&admin,registry,SV(state.upload_id.data),now,NULL));
    assert(!file_count(".bank-upload")); bank_upload_state_free(&state);
}

/**
 * @brief Kiểm chứng <code>supported</code> <code>headers</code> bằng dữ liệu thử.
 */
static void test_supported_headers(void)
{
    struct { AssetKind kind; const char *mime; unsigned char bytes[48]; size_t length; } cases[]={
        {ASSET_IMAGE,"image/jpeg",{0xff,0xd8,0xff,0xe0},4},
        {ASSET_IMAGE,"image/gif","GIF89a\x01\0\x01\0\0\0\0",13},
        {ASSET_IMAGE,"image/webp","RIFF\x08\0\0\0WEBPVP8 ",16},
        {ASSET_AUDIO,"audio/flac","fLaC\0\0\0\0",8},
        {ASSET_AUDIO,"audio/mpeg",{0xff,0xfb,0x90,0},4},
        {ASSET_AUDIO,"audio/mp3",{'I','D','3',4,0,0,0,0,0,0,0xff,0xfb,0x90,0},14},
        {ASSET_AUDIO,"audio/x-wav","RIFF\x04\0\0\0WAVE",12},
        {ASSET_AUDIO,"audio/ogg",{'O','g','g','S',0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,8,'O','p','u','s','H','e','a','d'},36}
    };
    for(size_t i=0;i<sizeof cases/sizeof *cases;++i) {
        BankUploadState state=begin_upload(cases[i].kind,cases[i].mime,(int64_t)cases[i].length);
        send_bytes(&state,cases[i].bytes,cases[i].length); AssetMetadata asset={0};
        OK(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&asset,NULL));
        assert(asset.kind==cases[i].kind); asset_metadata_free(&asset); bank_upload_state_free(&state);
    }
    /* Ogg video không được chấp nhận như audio chỉ vì có chữ ký container. */
    unsigned char ogg[36]={'O','g','g','S',0,2}; ogg[26]=1; ogg[27]=8; memcpy(ogg+28,"theora  ",8);
    BankUploadState state=begin_upload(ASSET_AUDIO,"audio/ogg",sizeof ogg); send_bytes(&state,ogg,sizeof ogg);
    AssetMetadata asset={0}; EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&asset,NULL),APP_INVALID_PAYLOAD);
    bank_upload_state_free(&state);
}

/**
 * @brief Kiểm chứng <code>multiple</code> <code>chunks</code> <code>and</code> bảng đăng ký
 *   <code>limits</code> bằng dữ liệu thử.
 */
static void test_multiple_chunks_and_registry_limits(void)
{
    BankUploadRegistry *invalid=NULL; BankUploadLimits limits=NQ_BANK_UPLOAD_DEFAULT_LIMITS;
    limits.maximum_uploads=0; EXPECT(bank_upload_registry_create(&limits,&invalid,NULL),APP_INVALID_PAYLOAD); assert(!invalid);
    limits=NQ_BANK_UPLOAD_DEFAULT_LIMITS; limits.maximum_file_bytes=0;
    EXPECT(bank_upload_registry_create(&limits,&invalid,NULL),APP_INVALID_PAYLOAD);
    limits=NQ_BANK_UPLOAD_DEFAULT_LIMITS; limits.idle_timeout_seconds=0;
    EXPECT(bank_upload_registry_create(&limits,&invalid,NULL),APP_INVALID_PAYLOAD);
    const size_t length=2*49152+7; unsigned char *bytes=calloc(length,1); assert(bytes); memcpy(bytes,"RIFF",4); memcpy(bytes+8,"WAVE",4);
    BankUploadState state=begin_upload(ASSET_AUDIO,"audio/wav",(int64_t)length); send_bytes(&state,bytes,length);
    AssetMetadata asset={0}; OK(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&asset,NULL));
    unsigned char digest[32]; char hex[65]; crypto_hash_sha256(digest,bytes,length); sodium_bin2hex(hex,sizeof hex,digest,sizeof digest);
    assert(!strcmp(hex,asset.sha256) && asset.byte_size==(int64_t)length);
    BankAssetChunkInput input={SV(asset.id.data),0,49152}; BankAssetChunk chunk={0};
    OK(service_bank_get_asset_chunk(&services,&admin,&input,now,&chunk,NULL)); assert(chunk.data_base64.length==65536 && !chunk.eof);
    bank_asset_chunk_free(&chunk);
    input.offset=2*49152; OK(service_bank_get_asset_chunk(&services,&admin,&input,now,&chunk,NULL)); assert(chunk.eof && chunk.data_base64.length==12);
    bank_asset_chunk_free(&chunk); bank_upload_state_free(&state); asset_metadata_free(&asset); free(bytes);
}

/**
 * @brief Kiểm chứng <code>finish</code> đọc lỗi <code>classification</code> bằng dữ liệu thử.
 */
static void test_finish_read_error_classification(void)
{
    size_t png_length; unsigned char *png=file_bytes("../sql/demo-assets/library-hours-v1.png",&png_length);
    unsigned char ogg[36]={'O','g','g','S',0,2}; ogg[26]=1; ogg[27]=8; memcpy(ogg+28,"OpusHead",8);
    const unsigned char mp3[]={'I','D','3',4,0,0,0,0,0,0,0xff,0xfb,0x90,0};
    const struct { AssetKind kind; const char *mime; const unsigned char *bytes; size_t length; } files[]={
        {ASSET_IMAGE,"image/png",png,png_length}, {ASSET_AUDIO,"audio/ogg",ogg,sizeof ogg},
        {ASSET_AUDIO,"audio/mpeg",mp3,sizeof mp3}
    };
    const struct { size_t file; int read_call, mode; } failures[]={
        {0,1,0}, /* EIO khi đọc header đầu. */
        {0,1,1}, /* EOF bất ngờ trên file đã xác minh kích thước. */
        {0,2,0}, /* Header đúng, EIO trong lượt đọc để băm. */
        {1,2,0}, /* EIO khi đọc codec ở offset Ogg. */
        {2,2,0}  /* EIO khi đọc frame MPEG sau ID3. */
    };
    for(size_t i=0;i<sizeof failures/sizeof *failures;++i) {
        size_t index=failures[i].file;
        BankUploadState state=begin_upload(files[index].kind,files[index].mime,(int64_t)files[index].length);
        send_bytes(&state,files[index].bytes,files[index].length);
        read_calls=0; fail_read_call=failures[i].read_call; fail_read_mode=failures[i].mode;
        AssetMetadata out={0}; AppError error={0};
        EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,&error),APP_INTERNAL_ERROR);
        assert(read_calls==failures[i].read_call && error.code==APP_INTERNAL_ERROR && !out.id.data);
        fail_read_call=0;
        assert(sqlite3_get_autocommit(services.db) && scalar("SELECT count(*) FROM assets")==2
            && !file_count("bank-assets") && !file_count(".bank-upload"));
        EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,NULL),APP_INVALID_STATE);
        bank_upload_state_free(&state);
    }
    /* EINTR/đọc một phần phải tiếp tục được ở cả header và lượt băm, không coi là sai MIME. */
    BankUploadState state=begin_upload(ASSET_IMAGE,"image/png",(int64_t)png_length); send_bytes(&state,png,png_length);
    read_calls=0; fail_read_call=1; fail_read_mode=2; short_reads=1;
    AssetMetadata out={0}; OK(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,NULL));
    assert(read_calls>2 && out.kind==ASSET_IMAGE && out.byte_size==(int64_t)png_length);
    read_calls=fail_read_call=fail_read_mode=short_reads=0;
    unsigned char hash[32]; char hex[65]; crypto_hash_sha256(hash,png,png_length); sodium_bin2hex(hex,sizeof hex,hash,sizeof hash);
    assert(!strcmp(hex,out.sha256));
    asset_metadata_free(&out); bank_upload_state_free(&state); free(png);
}

/**
 * @brief Kiểm chứng cơ sở dữ liệu <code>busy</code> bằng dữ liệu thử.
 */
static void test_db_busy(void)
{
    char path[256]; path_to(path,sizeof path,"busy.sqlite",""); sqlite3 *file=NULL,*locked=NULL,*original=services.db;
    assert(sqlite3_open(path,&file)==SQLITE_OK && sqlite3_open(path,&locked)==SQLITE_OK);
    sqlite3_backup *copy=sqlite3_backup_init(file,"main",original,"main"); assert(copy);
    assert(sqlite3_backup_step(copy,-1)==SQLITE_DONE && sqlite3_backup_finish(copy)==SQLITE_OK);
    services.db=file;
    size_t length; unsigned char *bytes=file_bytes("../sql/demo-assets/library-hours-v1.png",&length);
    BankUploadState state=begin_upload(ASSET_IMAGE,"image/png",(int64_t)length); send_bytes(&state,bytes,length);
    AssetMetadata out={0};
    sql_db(locked,"BEGIN IMMEDIATE");
    EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,NULL),APP_SERVER_BUSY);
    assert(file_count(".bank-upload")==1 && !out.id.data && sqlite3_get_autocommit(file));
    sql_db(locked,"ROLLBACK; BEGIN; SELECT * FROM users");
    EXPECT(service_bank_upload_finish(&services,&admin,registry,SV(state.upload_id.data),now,&out,NULL),APP_SERVER_BUSY);
    assert(!file_count(".bank-upload") && !file_count("bank-assets") && !out.id.data && sqlite3_get_autocommit(file));
    sql_db(locked,"ROLLBACK"); assert(scalar("SELECT count(*) FROM assets")==2);
    assert(!sqlite3_close(locked) && !sqlite3_close(file)); services.db=original; assert(!unlink(path));
    bank_upload_state_free(&state); free(bytes);
}

/**
 * @brief Kiểm chứng <code>paths</code> <code>and</code> <code>preview</code> bằng dữ liệu
 *   thử.
 */
static void test_paths_and_preview(void)
{
    char path[256]; path_to(path,sizeof path,".bank-upload",""); assert(!symlink("/tmp",path));
    BankUploadInput input={ASSET_IMAGE,SV("image/png"),1}; BankUploadState out={0};
    EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,NULL),APP_INTERNAL_ERROR); assert(!out.upload_id.data);
    assert(!unlink(path));
    AssetMetadata asset=upload_file("../sql/demo-assets/library-hours-v1.png",ASSET_IMAGE,"image/png");
    BankAssetChunkInput chunk_input={SV(asset.id.data),0,16}; BankAssetChunk chunk={0};
    BankAssetPage page={0}; Pagination p={10,0};
    OK(database_begin_immediate(services.db));
    EXPECT(service_bank_list_assets(&services,&admin,&p,now,&page,NULL),APP_INVALID_STATE);
    assert(!sqlite3_get_autocommit(services.db)); OK(database_rollback(services.db));
    AssetAccess access={0}; OK(database_begin_read(services.db));
    OK(repo_bank_find_asset_tx(services.db,SV(asset.id.data),&access,NULL)); OK(database_commit(services.db));
    path_to(path,sizeof path,"","");
    int n=snprintf(path,sizeof path,"%s/%s",root,access.storage_key.data); assert(n>0 && (size_t)n<sizeof path);
    assert(!unlink(path) && !symlink("/etc/passwd",path));
    EXPECT(service_bank_get_asset_chunk(&services,&admin,&chunk_input,now,&chunk,NULL),APP_ASSET_NOT_FOUND); assert(!chunk.asset_id.data);
    chunk_input.length=0; EXPECT(service_bank_get_asset_chunk(&services,&admin,&chunk_input,now,&chunk,NULL),APP_INVALID_PAYLOAD);
    asset_access_free(&access); asset_metadata_free(&asset);
    services.config=NULL; EXPECT(service_bank_upload_begin(&services,&admin,registry,&input,now,&out,NULL),APP_INVALID_STATE);
}

/**
 * @brief Kiểm chứng <code>restart</code> <code>and</code> <code>destroy</code> bằng dữ liệu
 *   thử.
 */
static void test_restart_and_destroy(void)
{
    BankUploadState state=begin_upload(ASSET_AUDIO,"audio/wav",12);
    bank_upload_registry_destroy(&registry); assert(!file_count(".bank-upload"));
    OK(bank_upload_registry_create(&NQ_BANK_UPLOAD_DEFAULT_LIMITS,&registry,NULL));
    EXPECT(service_bank_upload_abort(&services,&admin,registry,SV(state.upload_id.data),now,NULL),APP_INVALID_STATE);
    bank_upload_state_free(&state);
    /* Mô phỏng crash sau BEGIN bằng process con: registry mới không xóa file mồ côi không sở hữu. */
    pid_t child=fork(); assert(child>=0);
    if(!child) { BankUploadState orphan=begin_upload(ASSET_AUDIO,"audio/wav",12); (void)orphan; _exit(0); }
    int status=0; assert(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0);
    assert(file_count(".bank-upload")==1); bank_upload_expire(registry,now+1000); assert(file_count(".bank-upload")==1);
    clean_directory(".bank-upload");
    child=fork(); assert(child>=0);
    if(!child) {
        size_t length; unsigned char *bytes=file_bytes("../sql/demo-assets/library-hours-v1.png",&length);
        BankUploadState orphan=begin_upload(ASSET_IMAGE,"image/png",(int64_t)length); send_bytes(&orphan,bytes,length);
        fail_link=2; AssetMetadata asset={0}; (void)service_bank_upload_finish(&services,&admin,registry,SV(orphan.upload_id.data),now,&asset,NULL);
        _exit(1);
    }
    assert(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0);
    assert(file_count("bank-assets")==1 && file_count(".bank-upload")==1 && scalar("SELECT count(*) FROM assets")==2);
    bank_upload_expire(registry,now+1000); assert(file_count("bank-assets")==1);
    clean_directory(".bank-upload");
}

/**
 * @brief Chạy các ca kiểm thử trong tệp và báo kết quả qua trạng thái tiến trình.
 * @return 0 khi các ca trong tệp đã chạy xong; assert dừng tiến trình nếu có ca không đạt.
 */
int main(void)
{
    void (*const tests[])(void)={test_roundtrip_and_versions,test_pagination_and_repository,test_permissions_and_owner,
        test_limits_offsets_and_expiry,test_invalid_mime_and_actual_size,test_file_db_failures,test_partial_write_and_abort_failure,
        test_supported_headers,test_multiple_chunks_and_registry_limits,test_finish_read_error_classification,
        test_db_busy,test_paths_and_preview,test_restart_and_destroy,test_media_root_sync_failure};
    for(size_t i=0;i<sizeof tests/sizeof *tests;++i) { setup(); tests[i](); teardown(); }
    puts("T09.2.6: 14 groups, media versions, preview, paging/frame, upload ownership/limits/expiry, MIME/hash, media_root fsync failure/retry, read error classification, partial I/O, DB busy and crash cleanup OK");
    return 0;
}
