#pragma once
// 4:1 sample rate conversion between the 32 kHz I2S bus (SPH0645 mic) and 8 kHz
// Codec2 audio. One Kaiser-windowed low-pass FIR (64 taps, cut-off 3.7 kHz at
// 32 kHz) serves both directions: Decim4 filters then keeps every 4th sample,
// Interp4 puts 3 zeros after each sample and filters (polyphase, gain 4).
// Header only, no Arduino calls, so the host test can check its response.
#include <math.h>
#include <string.h>

namespace resample {

static const int TAPS = 64;            // multiple of 4: 16 taps per polyphase branch
static const float CUTOFF_HZ = 3700.0f;
static const float RATE_HZ = 32000.0f;
static const float KAISER_BETA = 6.0f; // about 60 dB stop band

static inline double besselI0(double x) {
  double sum = 1.0, term = 1.0, q = x * x / 4.0;
  for (int k = 1; k < 40; k++) {
    term *= q / ((double)k * k);
    sum += term;
    if (term < 1e-12 * sum) break;
  }
  return sum;
}

// Low-pass taps, normalised to unity gain at DC.
static inline void design(float* h) {
  const double fc = CUTOFF_HZ / RATE_HZ;  // cycles per sample
  const double mid = (TAPS - 1) / 2.0;
  const double i0b = besselI0(KAISER_BETA);
  double sum = 0;
  for (int i = 0; i < TAPS; i++) {
    double t = i - mid;
    double sinc = t == 0 ? 2 * fc : sin(2 * M_PI * fc * t) / (M_PI * t);
    double r = t / mid;
    double w = besselI0(KAISER_BETA * sqrt(1.0 - r * r)) / i0b;
    h[i] = (float)(sinc * w);
    sum += h[i];
  }
  for (int i = 0; i < TAPS; i++) h[i] = (float)(h[i] / sum);
}

class Decim4 {
 public:
  void begin(const float* taps) { h_ = taps; reset(); }
  void reset() { memset(x_, 0, sizeof(x_)); pos_ = 0; phase_ = 0; }
  // Feed one 32 kHz sample; returns true and sets *out on every 4th one.
  bool push(float s, float* out) {
    x_[pos_] = x_[pos_ + TAPS] = s;      // doubled ring: the window is always contiguous
    pos_ = (pos_ + 1) % TAPS;
    if (++phase_ < 4) return false;
    phase_ = 0;
    const float* w = &x_[pos_];          // oldest .. newest
    float acc = 0;
    for (int i = 0; i < TAPS; i++) acc += h_[TAPS - 1 - i] * w[i];
    *out = acc;
    return true;
  }
 private:
  const float* h_ = nullptr;
  float x_[2 * TAPS];
  int pos_ = 0, phase_ = 0;
};

class Interp4 {
 public:
  void begin(const float* taps) { h_ = taps; reset(); }
  void reset() { memset(x_, 0, sizeof(x_)); pos_ = 0; }
  // One 8 kHz sample in, four 32 kHz samples out.
  void push(float s, float out[4]) {
    x_[pos_] = x_[pos_ + B] = s;
    pos_ = (pos_ + 1) % B;
    const float* w = &x_[pos_];          // oldest .. newest, B samples
    for (int p = 0; p < 4; p++) {
      float acc = 0;
      // Output p uses taps p, p+4, p+8, ... against the newest input first.
      for (int k = 0; k < B; k++) acc += h_[p + 4 * k] * w[B - 1 - k];
      out[p] = 4.0f * acc;
    }
  }
 private:
  static const int B = TAPS / 4;
  const float* h_ = nullptr;
  float x_[2 * B];
  int pos_ = 0;
};

// Where the mic's data sits in the 32-bit I2S word, from the OR of many left-slot
// words. The SPH0645 sends 18 data bits then zeros, so with correct timing the
// lowest bit that ever moves is bit 14. One bit late (the ESP32 read each bit one
// clock after it was sent) puts it at bit 13: fixable, shift left by one. One bit
// early puts it at 15 and loses the sign bit: needs another SD delay setting.
// Bits below 9 are ignored (the mic's line floats after its 24 bits).
enum class Align : unsigned char { NoData, Ok, Late, Early, Wide };

static inline Align alignOf(unsigned long orMask) {
  unsigned long m = orMask & 0xFFFFFE00UL;
  if (!m) return Align::NoData;
  int low = 9;
  while (!(m & (1UL << low))) low++;
  if (low == 14) return Align::Ok;
  if (low == 13) return Align::Late;
  if (low >= 15) return Align::Early;
  return Align::Wide;                    // more than 18 bits move (INMP441: 24 bits)
}

static inline const char* alignName(Align a) {
  switch (a) {
    case Align::NoData: return "no data";
    case Align::Ok: return "ok (18 bits)";
    case Align::Late: return "one bit late (corrected)";
    case Align::Early: return "one bit early (sign bit lost)";
    default: return "wide (more than 18 bits)";
  }
}

}  // namespace resample
