#pragma once
#include "bignum.h"
typedef struct { int x; } mbedtls_ecp_group;
typedef struct { int x; } mbedtls_ecp_point;
typedef enum { MBEDTLS_ECP_DP_SECP256R1 = 3 } mbedtls_ecp_group_id;
void mbedtls_ecp_group_init(mbedtls_ecp_group*);
void mbedtls_ecp_group_free(mbedtls_ecp_group*);
void mbedtls_ecp_point_init(mbedtls_ecp_point*);
void mbedtls_ecp_point_free(mbedtls_ecp_point*);
int mbedtls_ecp_group_load(mbedtls_ecp_group*, mbedtls_ecp_group_id);
int mbedtls_ecp_point_read_binary(const mbedtls_ecp_group*, mbedtls_ecp_point*, const unsigned char*, size_t);
int mbedtls_ecp_check_pubkey(const mbedtls_ecp_group*, const mbedtls_ecp_point*);
