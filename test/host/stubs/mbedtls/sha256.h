#pragma once
#include <cstddef>
int mbedtls_sha256(const unsigned char*, size_t, unsigned char*, int);
typedef struct { int x; } mbedtls_sha256_context;
void mbedtls_sha256_init(mbedtls_sha256_context*);
void mbedtls_sha256_free(mbedtls_sha256_context*);
int mbedtls_sha256_starts_ret(mbedtls_sha256_context*, int);
int mbedtls_sha256_update_ret(mbedtls_sha256_context*, const unsigned char*, size_t);
int mbedtls_sha256_finish_ret(mbedtls_sha256_context*, unsigned char*);
