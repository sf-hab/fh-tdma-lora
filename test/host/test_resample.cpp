// Host test for the 32 kHz <-> 8 kHz converter and the I2S word alignment check
// (src/resample.h, used with the SPH0645 mic). Build and run from this folder:
//   g++ -std=gnu++17 -O2 test_resample.cpp -o rst && ./rst
#include "../../src/resample.h"
#include <cstdio>
#include <cmath>
#include <initializer_list>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static float h[resample::TAPS];

// Gain in dB of a sine at f Hz (32 kHz) through Decim4, measured at 8 kHz.
static double decimGainDb(double f) {
  resample::Decim4 d;
  d.begin(h);
  double sum = 0;
  int n = 0;
  for (int i = 0; i < 32000; i++) {
    float out;
    if (d.push((float)sin(2 * M_PI * f * i / 32000.0), &out) && i > 4000) { sum += out * out; n++; }
  }
  return 10 * log10(sum / n / 0.5 + 1e-20);
}

// Interp4: sine at f Hz (8 kHz in) -> gain of the wanted tone and of its images.
static void interpGainDb(double f, double* wantDb, double* imageDb) {
  resample::Interp4 it;
  it.begin(h);
  static float y[4 * 8000];
  for (int i = 0; i < 8000; i++) it.push((float)sin(2 * M_PI * f * i / 8000.0), &y[4 * i]);
  // Correlate with the wanted tone and with the first image (8000 - f).
  auto power = [&](double g) {
    double re = 0, im = 0;
    int n = 0;
    for (int i = 4000; i < 4 * 8000; i++, n++) { re += y[i] * cos(2 * M_PI * g * i / 32000.0); im += y[i] * sin(2 * M_PI * g * i / 32000.0); }
    double a = 2 * sqrt(re * re + im * im) / n;
    return 20 * log10(a + 1e-20);
  };
  *wantDb = power(f);
  *imageDb = power(8000 - f);
}

int main() {
  resample::design(h);
  for (double f : {300.0, 1000.0, 2000.0, 3000.0}) {
    double g = decimGainDb(f);
    CHECK(fabs(g) < 1.0, "decimate %.0f Hz: %.2f dB, want within 1 dB", f, g);
  }
  // Tones that would fold into the speech band at 8 kHz.
  for (double f : {5500.0, 6000.0, 8000.0, 12000.0, 15000.0}) {
    double g = decimGainDb(f);
    CHECK(g < -45, "decimate %.0f Hz: %.1f dB, want below -45 dB", f, g);
  }
  for (double f : {300.0, 1000.0, 2000.0, 3000.0}) {
    double w, im;
    interpGainDb(f, &w, &im);
    CHECK(fabs(w) < 1.0, "interpolate %.0f Hz: %.2f dB, want within 1 dB", f, w);
    if (f <= 2000) CHECK(im < -45, "interpolate %.0f Hz: image %.1f dB, want below -45 dB", f, im);
  }
  // DC passes at unity both ways (the SPH0645's offset is removed after decimation).
  {
    resample::Decim4 d; d.begin(h);
    float out = 0;
    for (int i = 0; i < 400; i++) d.push(1000.0f, &out);
    CHECK(fabs(out - 1000.0f) < 1.0f, "decimate DC: %f", out);
    resample::Interp4 it; it.begin(h);
    float y[4];
    for (int i = 0; i < 100; i++) it.push(1000.0f, y);
    for (int p = 0; p < 4; p++) CHECK(fabs(y[p] - 1000.0f) < 5.0f, "interpolate DC phase %d: %f", p, y[p]);
  }

  using resample::Align;
  using resample::alignOf;
  // 18 data bits, MSB at 31: lowest moving bit 14.
  CHECK(alignOf(0xFFFFC000UL) == Align::Ok, "ok word");
  CHECK(alignOf(0xFFFFC000UL | 0xFFUL) == Align::Ok, "junk below bit 9 ignored");
  CHECK(alignOf(0x7FFFE000UL) == Align::Late, "late word");
  CHECK(alignOf(0xFFFF8000UL) == Align::Early, "early word");
  CHECK(alignOf(0xFFFFFF00UL) == Align::Wide, "24-bit mic");
  CHECK(alignOf(0x000000FFUL) == Align::NoData, "no data");
  CHECK(alignOf(0) == Align::NoData, "silence");

  printf(fails ? "%d FAILED\n" : "all resample tests passed\n", fails);
  return fails ? 1 : 0;
}
