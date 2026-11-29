#include "database.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "Usage: %s [database-path]\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *path = argc == 2 ? argv[1] : "data/nihonquiz.sqlite";
    sqlite3 *db = database_open(path);
    if (db == NULL) {
        return EXIT_FAILURE;
    }

    printf("NihonQuiz database ready: %s\n", path);
    /* Start the TCP event loop here when the network module is available. */
    sqlite3_close(db);
    return EXIT_SUCCESS;
}
