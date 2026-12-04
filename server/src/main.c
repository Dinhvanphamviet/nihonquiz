#include "service_context.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s [database-path] [--host HOST] [--port PORT] [--db PATH]\n"
            "       [--tls-cert PATH --tls-key PATH] [--log PATH] [--media-root PATH]\n"
            "       [--max-clients COUNT]\n", program);
}

int main(int argc, char **argv)
{
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        print_usage(stdout, argv[0]);
        return EXIT_SUCCESS;
    }

    ServerConfig config = {0};
    Application *app = NULL;
    AppError error = {0};
    if (config_load(argc, argv, &config, &error) != APP_OK) {
        fprintf(stderr, "%s\n", error.message);
        print_usage(stderr, argv[0]);
        return EXIT_FAILURE;
    }

    AppErrorCode code = app_init(&config, &app, &error);
    if (code == APP_OK) code = app_run(app, &error);
    if (code != APP_OK) fprintf(stderr, "%s\n", error.message);
    else if (config.certificate_path.data == NULL)
        printf("NihonQuiz database ready: %s\n", config.database_path.data);

    app_shutdown(&app);
    config_free(&config);
    return code == APP_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
