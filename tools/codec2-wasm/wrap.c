// Thin wrapper so the page can call Codec2 with the same settings as the firmware (src/voice.cpp).
#include <emscripten.h>
#include "codec2.h"
EMSCRIPTEN_KEEPALIVE struct CODEC2* c2_create(int bitrate) {
  int m = bitrate == 3200 ? CODEC2_MODE_3200 : bitrate == 2400 ? CODEC2_MODE_2400 :
          bitrate == 1600 ? CODEC2_MODE_1600 : bitrate == 1200 ? CODEC2_MODE_1200 : -1;
  if (m < 0) return 0;
  struct CODEC2* c = codec2_create(m);
  if (c) codec2_set_lpc_post_filter(c, 1, 0, 0.8f, 0.2f);
  return c;
}
EMSCRIPTEN_KEEPALIVE void c2_destroy(struct CODEC2* c) { codec2_destroy(c); }
EMSCRIPTEN_KEEPALIVE int c2_samples(struct CODEC2* c) { return codec2_samples_per_frame(c); }
EMSCRIPTEN_KEEPALIVE int c2_bytes(struct CODEC2* c) { return (codec2_bits_per_frame(c) + 7) / 8; }
EMSCRIPTEN_KEEPALIVE void c2_encode(struct CODEC2* c, unsigned char* bits, short* pcm) { codec2_encode(c, bits, pcm); }
EMSCRIPTEN_KEEPALIVE void c2_decode(struct CODEC2* c, short* pcm, const unsigned char* bits) { codec2_decode(c, pcm, bits); }
