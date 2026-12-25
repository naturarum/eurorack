// Copyright 2026 naturarum.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// Runs the whole processor in granular mode over a set of scenarios and
// writes the output as raw floats. Built twice by test_grain_segments.sh,
// with the stock sample-by-sample grain loop and with the segment one: the
// two outputs must be the same.

#define main reverb_render_main
#include "beads/test/reverb_render.cc"
#undef main

#include <cstring>

// The rounding of a 16-bit recording is about 98 dB below full scale.
const double kMaxErrorDb = -80.0;

struct Scenario {
  const char* name;
  int media;
  bool mono;
  float time, size, shape, pitch, density, feedback;
  // 0: never. 1: toggles every 0.7 s. 2: toggles at odd sample positions.
  int freeze;
  bool sweep;
};

const Scenario scenarios[] = {
  { "dense_long", 3, false, 0.4f, 0.90f, 0.5f, 0.0f, 0.95f, 0.0f, 0, false },
  { "dense_long_fb", 3, false, 0.4f, 0.90f, 0.5f, 0.0f, 0.95f, 0.6f, 0, false },
  { "at_head_pitch_up", 3, false, 0.0f, 0.75f, 0.3f, 12.0f, 0.9f, 0.4f, 0,
    false },
  { "at_head_pitch_down", 3, false, 0.0f, 0.75f, 0.8f, -12.0f, 0.9f, 0.4f, 0,
    false },
  { "at_tail", 3, false, 1.0f, 0.80f, 0.5f, -7.0f, 0.9f, 0.3f, 0, false },
  { "reverse", 3, false, 0.5f, 0.15f, 0.5f, 5.0f, 0.9f, 0.3f, 0, false },
  { "square_short", 3, false, 0.3f, 0.45f, 0.0f, 3.0f, 1.0f, 0.2f, 0, false },
  { "sparse", 3, false, 0.6f, 0.60f, 0.6f, -3.0f, 0.60f, 0.5f, 0, false },
  { "freeze_slow", 3, false, 0.3f, 0.80f, 0.5f, 7.0f, 0.9f, 0.5f, 1, false },
  { "freeze_fast", 3, false, 0.1f, 0.70f, 0.5f, -5.0f, 0.95f, 0.5f, 2, false },
  { "mono", 3, true, 0.2f, 0.85f, 0.4f, 2.0f, 0.95f, 0.4f, 1, false },
  { "sweep_all", 3, false, 0.5f, 0.50f, 0.5f, 0.0f, 0.9f, 0.5f, 1, true },
  { "quality_2", 2, false, 0.2f, 0.85f, 0.5f, 4.0f, 0.95f, 0.5f, 1, true },
  { "quality_1", 1, false, 0.2f, 0.85f, 0.5f, 4.0f, 0.95f, 0.5f, 1, true },
  { "quality_0_mono", 0, true, 0.2f, 0.85f, 0.5f, 4.0f, 0.95f, 0.5f, 1, true },
};

// Compares two output files, one scenario at a time.
int Compare(const char* reference_name, const char* name) {
  FILE* fp[2] = { fopen(reference_name, "rb"), fopen(name, "rb") };
  if (!fp[0] || !fp[1]) {
    fprintf(stderr, "missing file\n");
    return 1;
  }
  const size_t size = Loop(MakeDemo(), 2).size() * 2;
  vector<float> a(size), b(size);
  int errors = 0;
  printf("%-20s %10s %12s %14s %10s\n",
         "", "level dB", "error dB", "error/level dB", "worst");
  for (size_t n = 0; n < sizeof(scenarios) / sizeof(scenarios[0]); ++n) {
    if (fread(&a[0], sizeof(float), size, fp[0]) != size ||
        fread(&b[0], sizeof(float), size, fp[1]) != size) {
      fprintf(stderr, "short file\n");
      return 1;
    }
    double signal = 0.0, error = 0.0, worst = 0.0;
    size_t worst_at = 0;
    for (size_t i = 0; i < size; ++i) {
      const double e = double(a[i]) - b[i];
      signal += double(a[i]) * a[i];
      error += e * e;
      if (fabs(e) > worst) {
        worst = fabs(e);
        worst_at = i / 2;
      }
    }
    const double signal_db = 10.0 * log10(signal / size + 1e-30);
    const double error_db = 10.0 * log10(error / size + 1e-30);
    const bool bad = error_db - signal_db > kMaxErrorDb;
    errors += bad;
    printf("%-20s %10.1f %12.1f %14.1f %10.2g at %.4f s%s\n",
           scenarios[n].name, signal_db, error_db, error_db - signal_db,
           worst, worst_at / kSampleRate, bad ? "  <-- too much" : "");
  }
  return errors ? 1 : 0;
}

int main(int argc, char** argv) {
  if (argc == 4 && !strcmp(argv[1], "--compare")) {
    return Compare(argv[2], argv[3]);
  }
  if (argc < 2) {
    fprintf(stderr, "usage: %s <output file>\n", argv[0]);
    return 1;
  }
  FILE* fp = fopen(argv[1], "wb");
  srand(1);
  Signal in = Loop(MakeDemo(), 2);
  double total = 0.0;
  for (size_t n = 0; n < sizeof(scenarios) / sizeof(scenarios[0]); ++n) {
    const Scenario& sc = scenarios[n];
    uint8_t* buffers[3] = {
      delay_buffer_1, delay_buffer_1 + 256 * 1024, delay_buffer_2
    };
    stmlib::Random::Seed(0x21);
    processor.Init(buffers, reverb_buffer);
    processor.Configure(Processor::Media(sc.media), sc.mono);
    // The lower qualities run at lower sample rates, in smaller blocks.
    const size_t block = size_t(processor.sample_rate() / 4000.0f + 0.5f);
    Parameters p;
    RandomizedParameter* parameters[4] = {
      &p.time, &p.size, &p.shape, &p.pitch
    };
    for (int i = 0; i < 4; ++i) {
      parameters[i]->attenuverter = i == 3 ? 0.2f : 0.3f;
      parameters[i]->cv = 0.0f;
      parameters[i]->has_cv = false;
    }
    p.monophonic_mode = false;
    Processor::MixParameters m;
    m.dry_wet = 0.8f;
    // No reverb: its 16-bit memory turns the smallest difference into a
    // different rounding noise.
    m.reverb_amount = 0.0f;
    m.output_gate = false;
    m.reverb = Preset(0.5f);
    m.reverb.ducking = 0.0f;
    ModulatedParameter d;
    d.cv = 0.0f;
    bool freeze[24];
    Signal out(in.size());
    auto start = chrono::steady_clock::now();
    for (size_t i = 0; i + block <= in.size(); i += block) {
      const float t = float(i) / float(in.size());
      const float lfo = sc.sweep ? sinf(t * 40.0f) : 0.0f;
      const float lfo2 = sc.sweep ? sinf(t * 23.0f + 1.0f) : 0.0f;
      p.time.base = sc.time + (sc.sweep ? 0.5f * lfo : 0.0f);
      CONSTRAIN(p.time.base, 0.0f, 1.0f);
      p.size.base = sc.size + (sc.sweep ? 0.45f * lfo2 : 0.0f);
      CONSTRAIN(p.size.base, 0.0f, 1.0f);
      p.shape.base = sc.shape + 0.5f * lfo;
      CONSTRAIN(p.shape.base, 0.0f, 1.0f);
      p.pitch.base = sc.pitch + 12.0f * lfo2;
      d.base = sc.density;
      m.feedback = sc.feedback;
      for (size_t j = 0; j < block; ++j) {
        bool f = false;
        if (sc.freeze == 1) {
          f = (int(float(i + j) / (0.7f * kSampleRate)) & 1) != 0;
        } else if (sc.freeze == 2) {
          f = (((i + j) / 1777) & 1) != 0;
        }
        freeze[j] = f;
      }
      processor.Process(
          SEED_BUTTON_STATE_LOCKED, NULL, freeze, d, p, m,
          &in[i], &out[i], block);
    }
    const double elapsed = chrono::duration<double>(
        chrono::steady_clock::now() - start).count();
    total += elapsed;
    const float peak = PeakAndCheck(out, sc.name);
    printf("%-20s %6.1f%% of real time, peak %.3f, %.1f dB\n",
           sc.name, 100.0 * elapsed / (double(in.size()) / kSampleRate),
           peak, RmsDb(out));
    fwrite(&out[0], sizeof(FloatFrame), out.size(), fp);
  }
  fclose(fp);
  printf("total %.3f s\n", total);
  return 0;
}
