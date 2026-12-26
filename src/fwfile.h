#pragma once
// Firmware update file (.fhu), board side. Portable: no ESP-IDF calls, so the host
// test (test/host/test_fwfile.cpp) runs the same code.
//
// Layout (little-endian), made by tools/fhupdate.py:
//   0   4   magic "FHU1"
//   4   2   header size (128)
//   6   2   format (1)
//   8  24   board env, e.g. "heltec_v3" (NUL padded)
//  32  16   firmware version, e.g. "0.36.0" (NUL padded)
//  48   4   image length in bytes
//  52  32   SHA-256 of the image
//  84  44   reserved (zero)
// 128  64   ECDSA P-256 signature (r || s, 32 bytes each) of SHA-256(bytes 0-127)
// 192   n   the ESP32 app image (firmware.bin)
//
// The signature covers the header, and the header carries the image's hash, so a
// board checks the signature before the first image byte and the hash at the end.
#include <stddef.h>
#include <stdint.h>

namespace fwfile {

static const size_t HEADER_LEN = 128;
static const size_t SIG_LEN = 64;
static const size_t PREFIX_LEN = HEADER_LEN + SIG_LEN;  // 192: the image starts here
static const size_t PUBKEY_LEN = 65;                     // uncompressed P-256 point (0x04 || X || Y)

struct Header {
  char board[25];
  char version[17];
  uint32_t imageLen;
  uint8_t imageSha[32];
};

enum class Check {
  Ok,
  BadMagic,      // not an update file
  BadFormat,     // a newer file format this firmware doesn't read
  WrongBoard,    // made for another board type
  TooBig,        // image larger than the spare flash slot
  NoKey,         // this firmware was built without an update key
  BadSignature,  // not signed with the key this firmware trusts
};
const char* checkText(Check c);

// prefix = the first PREFIX_LEN bytes of the file. Parses into h even when the check fails
// (as far as it got), so the caller can say which board or version the file is for.
Check checkPrefix(const uint8_t* prefix, const char* myBoard, uint32_t maxImage,
                  const uint8_t pubkey[PUBKEY_LEN], Header& h);

bool keyIsSet(const uint8_t pubkey[PUBKEY_LEN]);  // false for the all-zero placeholder

// ECDSA P-256 / SHA-256 signature check of a 32-byte hash.
bool verifySig(const uint8_t hash[32], const uint8_t sig[SIG_LEN], const uint8_t pubkey[PUBKEY_LEN]);

// Incremental SHA-256 of the image as it arrives.
class Sha256 {
 public:
  Sha256();
  ~Sha256();
  void start();
  void update(const uint8_t* p, size_t n);
  void finish(uint8_t out[32]);

 private:
  void* ctx_;
};

}  // namespace fwfile
