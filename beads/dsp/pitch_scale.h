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
//
// -----------------------------------------------------------------------------
//
// Scales for the random transposition of the grains.
//
// Only the random part of the transposition snaps to the scale. The PITCH
// knob is its root, and still moves freely. With a CV patched, there is only a
// random part when the attenuverter is on the left.

#ifndef BEADS_DSP_PITCH_SCALE_H_
#define BEADS_DSP_PITCH_SCALE_H_

#include "stmlib/stmlib.h"

#include <cmath>

namespace beads {

enum PitchScale {
  PITCH_SCALE_OFF,
  PITCH_SCALE_OCTAVES,
  PITCH_SCALE_FIFTHS,
  PITCH_SCALE_PENTATONIC,
  PITCH_SCALE_MINOR,
  PITCH_SCALE_MAJOR,
  PITCH_SCALE_LAST
};

// Closest note of the scale, in semitones from the root.
inline float SnapToScale(int scale, float semitones) {
  // One bit per semitone.
  const uint16_t notes[PITCH_SCALE_LAST] = {
    0xfff,
    (1 << 0),
    (1 << 0) | (1 << 7),
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11)
  };
  if (scale <= PITCH_SCALE_OFF || scale >= PITCH_SCALE_LAST) {
    return semitones;
  }
  const float octave = floorf(semitones * (1.0f / 12.0f)) * 12.0f;
  const float x = semitones - octave;
  float best = 0.0f;
  float best_distance = x;
  for (int i = 1; i <= 12; ++i) {
    if (notes[scale] & (1 << (i % 12))) {
      const float distance = fabsf(x - float(i));
      if (distance < best_distance) {
        best_distance = distance;
        best = float(i);
      }
    }
  }
  return octave + best;
}

}  // namespace beads

#endif  // BEADS_DSP_PITCH_SCALE_H_
