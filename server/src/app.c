#include "service_context.h"

#include "database.h"
#include <stdlib.h>

struct Application {
    ServerConfig config;
    ServiceContext services;
    bool ran;
};

AppErrorCode app_init(const ServerConfig *config, Application **out, AppError *error)
{
    Application *app = calloc(1, sizeof *app);
    const char *message = "Cannot allocate server application";
    AppErrorCode code = APP_INTERNAL_ERROR;
    if (app == NULL) goto fail;

    code = config_copy(config, &app->config);
    if (code != APP_OK) goto fail;
    app->services.config = &app->config;

    code = logger_open(&app->config, &app->services.logger, error);
    if (code != APP_OK) {
        app_shutdown(&app);
        return code;
    }

    app->services.db = database_open(app->config.database_path.data);
    if (app->services.db == NULL) {
        code = APP_INTERNAL_ERROR;
        message = "Cannot initialize server database";
        logger_write(app->services.logger, LOG_ERROR, LOG_APPLICATION, NULL,
                     (StringView){ "database_open_failed", sizeof "database_open_failed" - 1 });
        goto fail;
    }

    *out = app;
    app_error_set(error, APP_OK);
    return APP_OK;

fail:
    app_shutdown(&app);
    if (error != NULL) *error = (AppError){ .code = code, .message = message };
    return code;
}

AppErrorCode app_run(Application *app, AppError *error)
{
    if (app == NULL || app->ran) {
        app_error_set(error, APP_INVALID_STATE);
        return APP_INVALID_STATE;
    }
    app->ran = true;
    AppErrorCode code = logger_write(app->services.logger, LOG_INFO, LOG_APPLICATION, NULL,
                                     (StringView){ "server_ready", sizeof "server_ready" - 1 });
    app_error_set(error, code);
    if (code != APP_OK && error != NULL) error->message = "Cannot write server startup log";
    /* T04 supplies the TLS transport and network loop at this boundary. */
    return code;
}

void app_shutdown(Application **value)
{
    if (value == NULL || *value == NULL) return;
    Application *app = *value;
    if (app->services.db != NULL) {
        sqlite3_close_v2(app->services.db);
        logger_write(app->services.logger, LOG_INFO, LOG_APPLICATION, NULL,
                     (StringView){ "server_stopped", sizeof "server_stopped" - 1 });
    }
    logger_close(&app->services.logger);
    config_free(&app->config);
    free(app);
    *value = NULL;
}
