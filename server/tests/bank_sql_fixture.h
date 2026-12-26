#ifndef NIHONQUIZ_BANK_SQL_FIXTURE_H
#define NIHONQUIZ_BANK_SQL_FIXTURE_H

#include <assert.h>
#include <stddef.h>
#include <sqlite3.h>

/* Chỉ dành cho regression fixture lịch sử: đổi cột ghi sang entry_id nhưng giữ
 * alias đọc group_id cho các assertion snapshot cũ. Không dùng trong database thật. */
static inline void bank_fixture_columns(sqlite3 *db)
{
    char *definitions[128], *drops[128];
    size_t count = 0;
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(db, "SELECT type,name,sql FROM sqlite_schema WHERE type IN ('view','trigger') AND sql IS NOT NULL ORDER BY type DESC", -1, &stmt, NULL) == SQLITE_OK);
    int rc;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        assert(count < 128);
        definitions[count] = sqlite3_mprintf("%s", sqlite3_column_text(stmt, 2));
        drops[count] = sqlite3_mprintf("DROP %s \"%w\"", sqlite3_column_text(stmt, 0), sqlite3_column_text(stmt, 1));
        assert(definitions[count] && drops[count]);
        ++count;
    }
    assert(rc == SQLITE_DONE);
    sqlite3_finalize(stmt);
    for (size_t i = 0; i < count; ++i) {
        assert(sqlite3_exec(db, drops[i], NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_free(drops[i]);
    }
    assert(sqlite3_exec(db,
        "ALTER TABLE questions RENAME COLUMN group_id TO entry_id;"
        "ALTER TABLE questions ADD COLUMN group_id INTEGER GENERATED ALWAYS AS (entry_id) VIRTUAL;"
        "ALTER TABLE stimuli RENAME COLUMN group_id TO entry_id;"
        "ALTER TABLE stimuli ADD COLUMN group_id INTEGER GENERATED ALWAYS AS (entry_id) VIRTUAL;"
        "CREATE INDEX fixture_questions_group ON questions(group_id,position);"
        "CREATE INDEX fixture_stimuli_group ON stimuli(group_id,position);",
        NULL, NULL, NULL) == SQLITE_OK);
    for (size_t i = 0; i < count; ++i) {
        assert(sqlite3_exec(db, definitions[i], NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_free(definitions[i]);
    }
}

/* Các ca kiểm thử C vẫn nạp fixture lịch sử v7 để giữ dữ liệu nhóm lỗi và đề cũ.
 * Metadata kho chỉ giữ mục có một câu, giống bước chuyển dữ liệu sang schema 8.
 * Bộ lọc bên dưới cần cho fixture v7 có dữ liệu lỗi; SQLite v8 thật dùng UNIQUE/FK, kiểm tra qua TLS. */
static const char bank_sql_fixture[] =
    "CREATE TABLE bank_question_ids(id INTEGER PRIMARY KEY);"
    "INSERT INTO bank_question_ids SELECT id FROM question_groups;"
    "CREATE TRIGGER fixture_question_id AFTER INSERT ON bank_question_ids BEGIN"
    " INSERT OR IGNORE INTO question_groups(id) VALUES(NEW.id); END;"
    "CREATE TRIGGER fixture_group_id AFTER INSERT ON question_groups BEGIN"
    " INSERT OR IGNORE INTO bank_question_ids(id) VALUES(NEW.id); END;"
    "CREATE VIEW bank_question_details AS SELECT g.* FROM question_groups g "
    "WHERE (SELECT count(*) FROM questions q WHERE q.group_id=g.id)=1;"
    "CREATE TRIGGER fixture_question_insert INSTEAD OF INSERT ON bank_question_details BEGIN"
    " UPDATE question_groups SET instructions_json=NEW.instructions_json,transcript=NEW.transcript,"
    " difficulty=NEW.difficulty,is_active=NEW.is_active WHERE id=NEW.id; END;"
    "CREATE TRIGGER fixture_question_update INSTEAD OF UPDATE ON bank_question_details BEGIN"
    " UPDATE question_groups SET instructions_json=NEW.instructions_json,transcript=NEW.transcript,"
    " difficulty=NEW.difficulty,is_active=NEW.is_active WHERE id=OLD.id; END;"
    "CREATE VIEW bank_question_nodes AS SELECT group_id AS entry_id,* FROM bank_group_nodes;"
    "CREATE VIEW bank_ready_questions AS SELECT group_id AS entry_id,* FROM bank_ready_groups;"
    "CREATE VIEW bank_public_questions AS SELECT group_id AS entry_id,json_set("
    "json_remove(json_extract(payload_json,'$.questions[0]'),'$.id'),"
    "'$.instructions',json_extract(payload_json,'$.instructions'),"
    "'$.stimuli',json_extract(payload_json,'$.stimuli'),"
    "'$.assets',json((SELECT json_group_array(json_remove(value,'$.storage_key')) "
    "FROM json_each(payload_json,'$.assets')))) AS payload_json FROM bank_group_payloads;";

#endif
