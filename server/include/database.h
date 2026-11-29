#ifndef NIHONQUIZ_DATABASE_H
#define NIHONQUIZ_DATABASE_H

#include <sqlite3.h>

/* The caller closes the connection with sqlite3_close(). */
sqlite3 *database_open(const char *path);

#endif
