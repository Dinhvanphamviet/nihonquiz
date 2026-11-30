#include "database.h"

#include <stdio.h>

enum {
    MIN_SQLITE_VERSION = 3038000,
    SCHEMA_VERSION = 6
};

sqlite3 *database_open(const char *path)
{
    if (sqlite3_libversion_number() < MIN_SQLITE_VERSION) {
        fprintf(stderr, "SQLite 3.38 or newer is required (found %s).\n",
                sqlite3_libversion());
        return NULL;
    }

    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, NULL);
    if (rc != SQLITE_OK || sqlite3_db_readonly(db, "main") != 0) {
        fprintf(stderr, "Cannot open writable database '%s': %s\n", path,
                rc == SQLITE_OK ? "read-only database" : sqlite3_errstr(rc));
        sqlite3_close(db);
        return NULL;
    }

    int foreign_keys = 0;
    rc = sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_FKEY, 1, &foreign_keys);
    if (rc != SQLITE_OK || foreign_keys != 1) {
        fprintf(stderr, "Cannot enable SQLite foreign keys for '%s'.\n", path);
        sqlite3_close(db);
        return NULL;
    }

    sqlite3_stmt *version = NULL;
    rc = sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &version, NULL);
    if (rc == SQLITE_OK) {
        rc = sqlite3_step(version);
    }
    const int schema_version = rc == SQLITE_ROW ? sqlite3_column_int(version, 0) : -1;
    sqlite3_finalize(version);
    if (schema_version != SCHEMA_VERSION) {
        fprintf(stderr, "Database '%s' has schema version %d (expected %d).\n",
                path, schema_version, SCHEMA_VERSION);
        sqlite3_close(db);
        return NULL;
    }

    return db;
}
