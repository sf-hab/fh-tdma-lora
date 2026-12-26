#ifndef ARDUINO_ARCH_NRF52  // ESP32 only; the nRF52840 version is in update_nrf52.cpp
#include "fwfile.h"
#include <string.h>
#include <stdlib.h>
#include "mbedtls/version.h"
#include "mbedtls/sha256.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/bignum.h"

#if MBEDTLS_VERSION_MAJOR >= 3
#define SHA_START(c) mbedtls_sha256_starts(c, 0)
#define SHA_UPDATE(c, p, n) mbedtls_sha256_update(c, p, n)
#define SHA_FINISH(c, o) mbedtls_sha256_finish(c, o)
#else
#define SHA_START(c) mbedtls_sha256_starts_ret(c, 0)
#define SHA_UPDATE(c, p, n) mbedtls_sha256_update_ret(c, p, n)
#define SHA_FINISH(c, o) mbedtls_sha256_finish_ret(c, o)
#endif

namespace fwfile {

static uint16_t rd16(const uint8_t* p) { return p[0] | (p[1] << 8); }
static uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

const char* checkText(Check c) {
  switch (c) {
    case Check::Ok: return "ok";
    case Check::BadMagic: return "not a firmware update file (.fhu)";
    case Check::BadFormat: return "update file format too new for this firmware";
    case Check::WrongBoard: return "made for another board type";
    case Check::TooBig: return "firmware too big for this board's spare flash slot";
    case Check::NoKey: return "this firmware has no update key built in: update it once over USB";
    case Check::BadSignature: return "signature not valid (not an official build, or the file is damaged)";
  }
  return "?";
}

bool keyIsSet(const uint8_t pubkey[PUBKEY_LEN]) {
  for (size_t i = 0; i < PUBKEY_LEN; i++)
    if (pubkey[i]) return true;
  return false;
}

Check checkPrefix(const uint8_t* p, const char* myBoard, uint32_t maxImage, const uint8_t pubkey[PUBKEY_LEN],
                  Header& h) {
  memset(&h, 0, sizeof(h));
  if (memcmp(p, "FHU1", 4) != 0 || rd16(p + 4) != HEADER_LEN) return Check::BadMagic;
  memcpy(h.board, p + 8, 24);
  memcpy(h.version, p + 32, 16);
  h.imageLen = rd32(p + 48);
  memcpy(h.imageSha, p + 52, 32);
  if (rd16(p + 6) != 1) return Check::BadFormat;
  // Signature first: an unsigned file's board name and size mean nothing.
  if (!keyIsSet(pubkey)) return Check::NoKey;
  uint8_t hash[32];
  Sha256 sha;
  sha.start();
  sha.update(p, HEADER_LEN);
  sha.finish(hash);
  if (!verifySig(hash, p + HEADER_LEN, pubkey)) return Check::BadSignature;
  if (strcmp(h.board, myBoard) != 0) return Check::WrongBoard;
  if (h.imageLen == 0 || h.imageLen > maxImage) return Check::TooBig;
  return Check::Ok;
}

bool verifySig(const uint8_t hash[32], const uint8_t sig[SIG_LEN], const uint8_t pubkey[PUBKEY_LEN]) {
  mbedtls_ecp_group grp;
  mbedtls_ecp_point q;
  mbedtls_mpi r, s;
  mbedtls_ecp_group_init(&grp);
  mbedtls_ecp_point_init(&q);
  mbedtls_mpi_init(&r);
  mbedtls_mpi_init(&s);
  bool ok = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
            mbedtls_ecp_point_read_binary(&grp, &q, pubkey, PUBKEY_LEN) == 0 &&
            mbedtls_ecp_check_pubkey(&grp, &q) == 0 && mbedtls_mpi_read_binary(&r, sig, 32) == 0 &&
            mbedtls_mpi_read_binary(&s, sig + 32, 32) == 0 && mbedtls_ecdsa_verify(&grp, hash, 32, &q, &r, &s) == 0;
  mbedtls_mpi_free(&s);
  mbedtls_mpi_free(&r);
  mbedtls_ecp_point_free(&q);
  mbedtls_ecp_group_free(&grp);
  return ok;
}

Sha256::Sha256() {
  ctx_ = malloc(sizeof(mbedtls_sha256_context));
  mbedtls_sha256_init((mbedtls_sha256_context*)ctx_);
}
Sha256::~Sha256() {
  mbedtls_sha256_free((mbedtls_sha256_context*)ctx_);
  free(ctx_);
}
void Sha256::start() { SHA_START((mbedtls_sha256_context*)ctx_); }
void Sha256::update(const uint8_t* p, size_t n) { SHA_UPDATE((mbedtls_sha256_context*)ctx_, p, n); }
void Sha256::finish(uint8_t out[32]) { SHA_FINISH((mbedtls_sha256_context*)ctx_, out); }

}  // namespace fwfile
#endif  // !ARDUINO_ARCH_NRF52
