/* T07 - Đinh Văn Phạm Việt: mật khẩu Argon2id, không truy cập DB/socket. */
#include "auth_internal.h"
#include <sodium.h>

bool password_registration_valid(StringView password)
{
    if (password.length > NQ_PASSWORD_MAX_BYTES || !auth_text(password)) return false;
    size_t characters = 0;
    bool number = false, special = false;
    for (size_t i = 0; i < password.length; ++i) {
        unsigned char c = (unsigned char)password.data[i];
        if ((c & 0xc0) != 0x80) ++characters;
        if (c >= '0' && c <= '9') number = true;
        if ((c >= 0x21 && c <= 0x2f) || (c >= 0x3a && c <= 0x40)
            || (c >= 0x5b && c <= 0x60) || (c >= 0x7b && c <= 0x7e)) special = true;
    }
    return characters >= NQ_REGISTRATION_PASSWORD_MIN_CHARACTERS && number && special;
}

AppErrorCode password_hash(StringView password, OwnedString *out, AppError *error)
{
    if (!out || password.length < NQ_PASSWORD_MIN_BYTES || password.length > NQ_PASSWORD_MAX_BYTES || !auth_text(password))
        return auth_error(error, APP_INVALID_PAYLOAD);
    if (sodium_init() < 0) return auth_error(error, APP_INTERNAL_ERROR);
    char encoded[crypto_pwhash_STRBYTES] = {0};
    int rc = crypto_pwhash_str_alg(encoded, password.data, password.length,
        crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE, crypto_pwhash_ALG_ARGON2ID13);
    if (rc == 0) {
        size_t length = strlen(encoded);
        out->data = malloc(length + 1);
        if (out->data) { memcpy(out->data, encoded, length + 1); out->length = length; }
    }
    sodium_memzero(encoded, sizeof encoded);
    return auth_error(error, rc == 0 && out->data ? APP_OK : APP_INTERNAL_ERROR);
}

AppErrorCode password_verify(StringView password, StringView encoded, bool *out_matches, AppError *error)
{
    if (out_matches) *out_matches = false;
    if (!out_matches || password.length < NQ_PASSWORD_MIN_BYTES || password.length > NQ_PASSWORD_MAX_BYTES || !auth_text(password))
        return auth_error(error, APP_INVALID_PAYLOAD);
    if (!encoded.data || encoded.length >= crypto_pwhash_STRBYTES || memchr(encoded.data, 0, encoded.length)
        || sodium_init() < 0) return auth_error(error, APP_INTERNAL_ERROR);
    char hash[crypto_pwhash_STRBYTES] = {0};
    memcpy(hash, encoded.data, encoded.length);
    int valid = crypto_pwhash_str_needs_rehash(hash, crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE);
    if (valid >= 0) *out_matches = crypto_pwhash_str_verify(hash, password.data, password.length) == 0;
    sodium_memzero(hash, sizeof hash);
    return auth_error(error, valid < 0 ? APP_INTERNAL_ERROR : APP_OK);
}
