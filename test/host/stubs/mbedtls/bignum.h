#pragma once
#include <cstddef>
typedef struct { int x; } mbedtls_mpi;
void mbedtls_mpi_init(mbedtls_mpi*);
void mbedtls_mpi_free(mbedtls_mpi*);
int mbedtls_mpi_read_binary(mbedtls_mpi*, const unsigned char*, size_t);
