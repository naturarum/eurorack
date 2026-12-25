// Copyright 2017 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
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
// Granular player.

#ifndef BEADS_DSP_DELAY_GRANULAR_PLAYER_H_
#define BEADS_DSP_DELAY_GRANULAR_PLAYER_H_

#include "stmlib/stmlib.h"

#include "beads/dsp/delay_grain.h"
#include "beads/dsp/granular_player.h"

namespace beads {

class DelayGranularPlayer : public GranularPlayer<DelayGrain, 32> {
 public:
  DelayGranularPlayer() { }
  ~DelayGranularPlayer() { }
  
  void Init(float sample_rate) {
    GranularPlayer<DelayGrain, 32>::Init(sample_rate);
    HermiteTable<0>::Init();
    num_live_grains_ = 0;
  }
  
  template<typename DelayLineType>
  inline void Render(
      const DelayLineType* delay_line,
      const TriggerGenerator::Output& trigger,
      const Parameters& p,
      FloatFrame* out) {
    StartGrain(delay_line, trigger, p);

    for (int i = 0; i < num_voices_; ++i) {
      grain_[i].Render<HEAD_CROSSING_POLICY_STOP, true>(delay_line, out);
    }

    Tick();  // Required to estimate the timing between grains.
  }
  
  // Render, in two parts, for a stretch of n samples with no new grain after
  // the first one and no change of the FREEZE state. 16-bit recordings only.
  //
  // BeginSegment is called on the first sample, after it has been written to
  // the delay line. It starts the new grain, if any, and renders the whole
  // stretch for almost all the grains, one grain after the other. out[0] to
  // out[n - 1] must be zero.
  //
  // RenderLive is then called on each of the n samples, after it has been
  // written. It renders the few grains that need the stock code.
  template<typename DelayLineType>
  inline void BeginSegment(
      const DelayLineType* delay_line,
      const TriggerGenerator::Output& trigger,
      const Parameters& p,
      FloatFrame* out,
      int n) {
    StartGrain(delay_line, trigger, p);
    
    GrainKernelJob job[NUM_GRAINS];
    int num_jobs = 0;
    num_live_grains_ = 0;
    const float inv_span = n > 1 ? 1.0f / float(n - 1) : 0.0f;
    for (int i = 0; i < num_voices_; ++i) {
      if (grain_[i].done()) {
        continue;
      }
      if (grain_[i].PrepareSegment(delay_line, n, inv_span, &job[num_jobs])) {
        ++num_jobs;
      } else {
        live_grain_[num_live_grains_++] = &grain_[i];
      }
    }
    
    for (int i = 0; i < num_jobs; ++i) {
      if (i + 1 < num_jobs) {
        // Asks for the samples of the next grain while this one renders:
        // the memory needs tens of cycles to answer.
        const int16_t* next = job[i + 1].base + \
            (job[i + 1].position >> 10) * DelayLineType::NUM_CHANNELS;
        __builtin_prefetch(next);
        __builtin_prefetch(next + (job[i + 1].speed > 0 ? -16 : 16));
      }
      RenderGrainKernel<DelayLineType::NUM_CHANNELS>(job[i], out, n);
    }
  }
  
  template<typename DelayLineType>
  inline void RenderLive(const DelayLineType* delay_line, FloatFrame* out) {
    for (int i = 0; i < num_live_grains_; ++i) {
      live_grain_[i]->Render<HEAD_CROSSING_POLICY_STOP, true>(delay_line, out);
    }
    Tick();
  }

 private:
  template<typename DelayLineType>
  inline void StartGrain(
      const DelayLineType* delay_line,
      const TriggerGenerator::Output& trigger,
      const Parameters& p) {
    if (trigger.trigger) {
      const float duration = p.size.value();
      const bool reverse = duration < 0.3333333f;

      float amplitude, pan;
      ComputeGrainAmplitudeAndPan(trigger, p, &amplitude, &pan);
      
      const int safety = DelayGrain::head_crossing_safety_zone + 1;
      const int max_delay = delay_line->duration() - 2 * safety;

      new_grain()->Start(
          delay_line,
          p.time.value() * float(max_delay) + float(safety),
          (reverse ? -1.0f : 1.0f) * p.pitch.pitch_value(),
          ComputeGrainDuration(duration),
          p.shape.value(),
          amplitude, pan,
          trigger.fractional_sample);
      SortGrainList(p.monophonic_mode);
    }
  }
  
  DelayGrain* live_grain_[NUM_GRAINS];
  int num_live_grains_;

  DISALLOW_COPY_AND_ASSIGN(DelayGranularPlayer);
};

}  // namespace beads

#endif  // BEADS_DSP_DELAY_GRANULAR_PLAYER_H_
