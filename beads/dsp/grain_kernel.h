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
// Renders a stretch of a grain that reads 16-bit samples, in fixed point.
//
// The stock code loads the 8 samples (4 stereo frames) needed by the Hermite
// interpolation one by one, converts and scales each of them, then evaluates
// the polynomial in floating point. Here, the four weights of the polynomial
// come from a table, which has one entry for each of the 1024 fractional
// positions a grain can take, and the dual 16-bit multiply-accumulate
// instructions of the Cortex-M7 work directly on the samples in memory.
//
// The weights are rounded to 16 bits: the error is about 96 dB below the
// grain, at the level of the rounding of the recording itself.
//
// The gain follows a parabola through the start, the middle and the end of
// the stretch.

#ifndef BEADS_DSP_GRAIN_KERNEL_H_
#define BEADS_DSP_GRAIN_KERNEL_H_

#include "stmlib/stmlib.h"

#include <cmath>

#include "beads/dsp/frame.h"

#if defined(__ARM_FEATURE_DSP) && !defined(TEST)
#include <arm_acle.h>
#define BEADS_GRAIN_KERNEL_SIMD
#endif  // __ARM_FEATURE_DSP

#ifdef __arm__
#define KERNEL_COMPACT \
    __attribute__ ((noinline, optimize ("no-unroll-loops")))
#else
#define KERNEL_COMPACT
#endif  // __arm__

namespace beads {

// The weights of 4 consecutive samples, packed by pairs.
struct HermiteWeights {
  int32_t w01;
  int32_t w23;
};

// A template only to let the table live in a header.
template<int dummy>
struct HermiteTable {
  static HermiteWeights entry[1024];
  
  static void Init() {
    for (int i = 0; i < 1024; ++i) {
      const float t = float(i) / 1024.0f;
      const float w[4] = {
        ((-0.5f * t + 1.0f) * t - 0.5f) * t,
        (1.5f * t - 2.5f) * t * t + 1.0f,
        ((-1.5f * t + 2.0f) * t + 0.5f) * t,
        (0.5f * t - 0.5f) * t * t
      };
      int32_t q[4];
      int32_t sum = 0;
      for (int j = 0; j < 4; ++j) {
        q[j] = static_cast<int32_t>(floorf(w[j] * 32767.0f + 0.5f));
        sum += q[j];
      }
      // The weights add up to exactly 1.
      q[t < 0.5f ? 1 : 2] += 32767 - sum;
      entry[i].w01 = Pack(q[0], q[1]);
      entry[i].w23 = Pack(q[2], q[3]);
    }
  }
  
  static inline int32_t Pack(int32_t a, int32_t b) {
    return static_cast<int32_t>(
        (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(a) & 0xffff));
  }
};

template<int dummy>
HermiteWeights HermiteTable<dummy>::entry[1024];

// Room to copy the samples read by a grain during a block, when they are not
// next to each other in memory. Enough for transpositions of up to +54
// semitones at 12 samples per block.
const int kGrainKernelScratchSize = 256;

struct GrainKernelJob {
  // Address that sample 0 of the recording would have, if the memory around
  // the grain was all in one piece.
  const int16_t* base;
  // Position of the first sample to read, and how much it goes down at each
  // sample. 10 fractional bits.
  int32_t position;
  int32_t speed;
  // Gain, and its first and second differences.
  float gain;
  float gain_increment;
  float gain_curvature;
  // Destination, source.
  float mix[2][2];
  // True when base is the scratch memory: to render before the next job.
  bool in_scratch;
};

// To go from the output of the multiply-accumulates to [-1, 1].
const float kGrainKernelScale = 1.0f / (32768.0f * 32767.0f);

#ifdef BEADS_GRAIN_KERNEL_SIMD

// The two lower halves, and the two upper halves.
#define KERNEL_PACK_LOW(result, a, b) \
    asm ("pkhbt %0, %1, %2, lsl #16" : "=r" (result) : "r" (a), "r" (b))
#define KERNEL_PACK_HIGH(result, a, b) \
    asm ("pkhtb %0, %2, %1, asr #16" : "=r" (result) : "r" (a), "r" (b))

inline int32_t KernelMultiply(int32_t a, int32_t b) {
  return __smuad(a, b);
}

inline int32_t KernelMultiplyAdd(int32_t a, int32_t b, int32_t sum) {
  return __smlad(a, b, sum);
}

#else

#define KERNEL_PACK_LOW(result, a, b) \
    result = HermiteTable<0>::Pack(a, b)
#define KERNEL_PACK_HIGH(result, a, b) \
    result = HermiteTable<0>::Pack((a) >> 16, (b) >> 16)

inline int32_t KernelMultiply(int32_t a, int32_t b) {
  return int32_t(int16_t(a & 0xffff)) * int32_t(int16_t(b & 0xffff)) + \
      (a >> 16) * (b >> 16);
}

inline int32_t KernelMultiplyAdd(int32_t a, int32_t b, int32_t sum) {
  return sum + KernelMultiply(a, b);
}

#endif  // BEADS_GRAIN_KERNEL_SIMD

struct UnalignedWord {
  int32_t value;
} __attribute__ ((packed, may_alias));

template<int num_channels>
inline void KernelInterpolate(
    const int16_t* base, int32_t position, int32_t* l, int32_t* r) {
  const HermiteWeights& w = HermiteTable<0>::entry[position & 1023];
  if (num_channels == 2) {
    const UnalignedWord* x = reinterpret_cast<const UnalignedWord*>(
        base) + (position >> 10);
    const int32_t x0 = x[0].value;
    const int32_t x1 = x[1].value;
    const int32_t x2 = x[2].value;
    const int32_t x3 = x[3].value;
    int32_t l01, r01, l23, r23;
    KERNEL_PACK_LOW(l01, x0, x1);
    KERNEL_PACK_HIGH(r01, x0, x1);
    KERNEL_PACK_LOW(l23, x2, x3);
    KERNEL_PACK_HIGH(r23, x2, x3);
    *l = KernelMultiplyAdd(l23, w.w23, KernelMultiply(l01, w.w01));
    *r = KernelMultiplyAdd(r23, w.w23, KernelMultiply(r01, w.w01));
  } else {
    const UnalignedWord* x = reinterpret_cast<const UnalignedWord*>(
        base + (position >> 10));
    *l = KernelMultiplyAdd(
        x[1].value, w.w23, KernelMultiply(x[0].value, w.w01));
  }
}

template<int num_channels>
KERNEL_COMPACT void RenderGrainKernel(
    const GrainKernelJob& job, FloatFrame* out, size_t size) {
  const int16_t* base = job.base;
  int32_t position = job.position;
  const int32_t speed = job.speed;
  float gain = job.gain;
  float gain_increment = job.gain_increment;
  const float gain_curvature = job.gain_curvature;
  const float ll = job.mix[0][0];
  const float lr = job.mix[0][1];
  const float rl = job.mix[1][0];
  const float rr = job.mix[1][1];
  
  // Two samples at a time: the chip does one while it waits for the other.
  if (size & 1) {
    int32_t l, r;
    KernelInterpolate<num_channels>(base, position, &l, &r);
    position -= speed;
    const float a = float(l) * gain;
    out->l += a * ll;
    out->r += a * rl;
    if (num_channels == 2) {
      const float b = float(r) * gain;
      out->l += b * lr;
      out->r += b * rr;
    }
    gain += gain_increment;
    gain_increment += gain_curvature;
    ++out;
  }
  for (size >>= 1; size; --size) {
    int32_t l0, r0, l1, r1;
    KernelInterpolate<num_channels>(base, position, &l0, &r0);
    position -= speed;
    KernelInterpolate<num_channels>(base, position, &l1, &r1);
    position -= speed;
    const float gain_1 = gain + gain_increment;
    gain_increment += gain_curvature;
    const float a0 = float(l0) * gain;
    const float a1 = float(l1) * gain_1;
    float out_l0 = out[0].l + a0 * ll;
    float out_l1 = out[1].l + a1 * ll;
    float out_r0 = out[0].r + a0 * rl;
    float out_r1 = out[1].r + a1 * rl;
    if (num_channels == 2) {
      const float b0 = float(r0) * gain;
      const float b1 = float(r1) * gain_1;
      out_l0 += b0 * lr;
      out_l1 += b1 * lr;
      out_r0 += b0 * rr;
      out_r1 += b1 * rr;
    }
    gain = gain_1 + gain_increment;
    gain_increment += gain_curvature;
    out[0].l = out_l0;
    out[0].r = out_r0;
    out[1].l = out_l1;
    out[1].r = out_r1;
    out += 2;
  }
}

}  // namespace beads

#endif  // BEADS_DSP_GRAIN_KERNEL_H_
