#include "net_internal.h"

#include <errno.h>
#include <limits.h>
#include <openssl/err.h>
#include <stdlib.h>

AppErrorCode tls_context_create(const ServerConfig *config, TlsContext **out, AppError *error)
{
    if (config->certificate_path.data == NULL || config->private_key_path.data == NULL)
        return net_error(error, APP_INVALID_PAYLOAD, "Server TLS requires a certificate and private key");

    TlsContext *tls = calloc(1, sizeof *tls);
    if (tls == NULL) return net_error(error, APP_INTERNAL_ERROR, "Cannot allocate TLS context");
    ERR_clear_error();
    tls->handle = SSL_CTX_new(TLS_server_method());
    if (tls->handle == NULL ||
        SSL_CTX_set_min_proto_version(tls->handle, TLS1_2_VERSION) != 1 ||
        SSL_CTX_use_certificate_chain_file(tls->handle, config->certificate_path.data) != 1 ||
        SSL_CTX_use_PrivateKey_file(tls->handle, config->private_key_path.data, SSL_FILETYPE_PEM) != 1 ||
        SSL_CTX_check_private_key(tls->handle) != 1) {
        tls_context_destroy(&tls);
        ERR_clear_error();
        return net_error(error, APP_INTERNAL_ERROR, "Cannot load server TLS certificate or matching private key");
    }
    SSL_CTX_set_mode(tls->handle, SSL_MODE_ENABLE_PARTIAL_WRITE);
    SSL_CTX_set_options(tls->handle, SSL_OP_NO_RENEGOTIATION);
    *out = tls;
    return net_error(error, APP_OK, NULL);
}

void tls_context_destroy(TlsContext **value)
{
    if (value == NULL || *value == NULL) return;
    SSL_CTX_free((*value)->handle);
    free(*value);
    *value = NULL;
}

static IoStatus transport_status(SSL *ssl, int result, AppError *error)
{
    if (result > 0) return IO_OK;
    switch (SSL_get_error(ssl, result)) {
    case SSL_ERROR_WANT_READ: return IO_WANT_READ;
    case SSL_ERROR_WANT_WRITE: return IO_WANT_WRITE;
    case SSL_ERROR_ZERO_RETURN: return IO_CLOSED;
    case SSL_ERROR_SYSCALL:
        if (result == 0 && errno == 0) return IO_CLOSED;
        break;
    default: break;
    }
    net_error(error, APP_INTERNAL_ERROR, "TLS transport failed");
    return IO_ERROR;
}

IoStatus tls_handshake_step(NetConnection *connection, AppError *error)
{
    ERR_clear_error();
    errno = 0;
    const int result = SSL_accept(connection->ssl);
    return transport_status(connection->ssl, result, error);
}

IoResult tls_read(NetConnection *connection, unsigned char *buffer, size_t capacity, AppError *error)
{
    ERR_clear_error();
    errno = 0;
    const int result = SSL_read(connection->ssl, buffer, (int)(capacity > INT_MAX ? INT_MAX : capacity));
    return (IoResult){ transport_status(connection->ssl, result, error), result > 0 ? (size_t)result : 0 };
}

IoResult tls_write(NetConnection *connection, const unsigned char *bytes, size_t length, AppError *error)
{
    ERR_clear_error();
    errno = 0;
    const int result = SSL_write(connection->ssl, bytes, (int)(length > INT_MAX ? INT_MAX : length));
    return (IoResult){ transport_status(connection->ssl, result, error), result > 0 ? (size_t)result : 0 };
}
