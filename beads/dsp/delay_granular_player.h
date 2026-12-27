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

template<int num_grains>
class DelayGranularPlayer : public GranularPlayer<DelayGrain, num_grains> {
 public:
  typedef GranularPlayer<DelayGrain, num_grains> Base;
  using Base::CountActiveGrains;
  using Base::ComputeGrainAmplitudeAndPan;
  using Base::ComputeGrainDuration;
  using Base::LimitGrainDuration;
  using Base::SortGrainList;
  using Base::Tick;
  using Base::UpdateGrainLife;
  using Base::new_grain;
  using Base::grain_;
  using Base::grain_interval_;
  using Base::grain_priority_list_;
  using Base::num_voices_;
  using Base::simple_scheduler_threshold_;

  DelayGranularPlayer() { }
  ~DelayGranularPlayer() { }
  
  void Init(float sample_rate) {
    Base::Init(sample_rate);
    HermiteTable<0>::Init();
    num_live_grains_ = 0;
    num_live_split_grains_ = 0;
  }
  
  template<typename DelayLineType>
  inline void Render(
      const DelayLineType* delay_line,
      const TriggerGenerator::Output& trigger,
      const Parameters& p,
      FloatFrame* out) {
    StartGrain(delay_line, trigger, p);

    for (int i = 0; i < num_voices_; ++i) {
      grain_[i].template Render<HEAD_CROSSING_POLICY_STOP, true>(
          delay_line, out);
    }

    Tick();  // Required to estimate the timing between grains.
  }
  
  // Render, for a span of n samples with no change of the FREEZE state, usually
  // a whole block. 16-bit recordings only.
  //
  // BeginSpan is called on the first sample, after it has been written to the
  // delay line. It renders the whole span for almost all the grains, one grain
  // after the other. out[0] to out[n - 1] must be zero.
  //
  // ContinueSpan is called on each of the next samples which has a trigger.
  // The new grain steals a voice and fades a few others out: only those are
  // rendered in several segments, from one trigger to the next.
  //
  // RenderLive is then called on each of the n samples, after it has been
  // written. It renders the few grains that need the stock code.
  template<typename DelayLineType>
  inline void BeginSpan(
      const DelayLineType* delay_line,
      const TriggerGenerator::Output* triggers,
      const Parameters& p,
      FloatFrame* out,
      int n) {
    StartGrain(delay_line, *triggers, p);
    
    const int segment = TimeToNextTrigger(triggers, n);
    int num_triggers = 0;
    for (int i = segment; i < n; ++i) {
      num_triggers += triggers[i].trigger;
    }
    std::fill(&split_[0], &split_[num_grains], false);
    if (num_triggers) {
      MarkSplitGrains(segment, num_triggers, p.monophonic_mode);
    }

    num_whole_grains_ = 0;
    num_split_grains_ = 0;
    num_live_grains_ = 0;
    num_live_split_grains_ = 0;
    
    GrainKernelJob job[num_grains];
    int16_t scratch[kGrainKernelScratchSize * DelayLineType::NUM_CHANNELS];
    int num_jobs = 0;
    const float inv_span = n > 1 ? 1.0f / float(n - 1) : 0.0f;
    for (int i = 0; i < num_voices_; ++i) {
      DelayGrain* grain = &grain_[i];
      if (split_[i]) {
        split_grain_[num_split_grains_++] = grain;
      } else if (grain->done()) {
        continue;
      } else if (grain->PrepareSegment(
          delay_line, n, inv_span, scratch, &job[num_jobs])) {
        num_jobs += QueueJob<DelayLineType>(job[num_jobs], out, n);
        if (num_triggers) {
          // The next new grain compares the time left in all the grains.
          grain->AddRemainingSamples(n - segment);
          whole_grain_[num_whole_grains_++] = grain;
        }
      } else {
        live_grain_[num_live_grains_++] = grain;
      }
    }
    RenderJobs<DelayLineType>(job, num_jobs, out, n);
    
    if (num_triggers) {
      RenderSplitGrains(delay_line, out, segment);
    }
  }
  
  template<typename DelayLineType>
  inline void ContinueSpan(
      const DelayLineType* delay_line,
      const TriggerGenerator::Output* triggers,
      const Parameters& p,
      FloatFrame* out,
      int n) {
    DelayGrain* stolen = new_grain();
    StartGrain(delay_line, *triggers, p);
    const int segment = TimeToNextTrigger(triggers, n);

    int num_whole_grains = 0;
    for (int i = 0; i < num_whole_grains_; ++i) {
      if (whole_grain_[i] != stolen) {
        whole_grain_[i]->AddRemainingSamples(-segment);
        whole_grain_[num_whole_grains++] = whole_grain_[i];
      }
    }
    num_whole_grains_ = num_whole_grains;
    
    // The stolen voice is one of the split ones, unless it was silent or
    // two grains had the same time left.
    if (!split_[stolen - &grain_[0]]) {
      split_[stolen - &grain_[0]] = true;
      if (std::find(
              &live_grain_[0],
              &live_grain_[num_live_grains_],
              stolen) == &live_grain_[num_live_grains_]) {
        split_grain_[num_split_grains_++] = stolen;
      }
    }
    RenderSplitGrains(delay_line, out, segment);
  }
  
  template<typename DelayLineType>
  inline void RenderLive(const DelayLineType* delay_line, FloatFrame* out) {
    for (int i = 0; i < num_live_grains_; ++i) {
      live_grain_[i]->template Render<HEAD_CROSSING_POLICY_STOP, true>(
          delay_line, out);
    }
    for (int i = 0; i < num_live_split_grains_; ++i) {
      live_split_grain_[i]->template Render<HEAD_CROSSING_POLICY_STOP, true>(
          delay_line, out);
    }
    Tick();
  }

 private:
  // Samples from the current one to the next with a trigger, or n.
  static inline int TimeToNextTrigger(
      const TriggerGenerator::Output* triggers, int n) {
    int i = 1;
    while (i < n && !triggers[i].trigger) {
      ++i;
    }
    return i;
  }
  
  // Finds the grains that the next triggers will steal or fade out, as
  // SortGrainList will do. The first of these triggers is in t samples.
  //
  // To be on the wrong side is harmless: the grain just fades out a few
  // samples late.
  inline void MarkSplitGrains(int t, int num_triggers, bool monophonic_mode) {
    const int num_safety_grains = 4;
    const int num_split = num_triggers + num_safety_grains;
    const bool sorted = grain_interval_ + t >= simple_scheduler_threshold_;
    if (monophonic_mode || num_split >= num_voices_ ||
        (sorted && num_triggers > 1)) {
      std::fill(&split_[0], &split_[num_voices_], true);
      return;
    }
    
    if (!sorted) {
      for (int i = 0; i < num_split; ++i) {
        split_[grain_priority_list_[i] - &grain_[0]] = true;
      }
      return;
    }
    
    // The voice to steal is already known, then come the grains with the least
    // time left.
    split_[grain_priority_list_[0] - &grain_[0]] = true;
    DelayGrain* first[num_safety_grains];
    int num_found = 0;
    for (int i = 1; i < num_voices_; ++i) {
      DelayGrain* grain = grain_priority_list_[i];
      int j = num_found;
      if (num_found < num_safety_grains) {
        ++num_found;
      } else if (DelayGrain::Compare(grain, first[num_safety_grains - 1])) {
        j = num_safety_grains - 1;
      } else {
        continue;
      }
      while (j > 0 && DelayGrain::Compare(grain, first[j - 1])) {
        first[j] = first[j - 1];
        --j;
      }
      first[j] = grain;
    }
    for (int i = 0; i < num_found; ++i) {
      split_[first[i] - &grain_[0]] = true;
    }
  }
  
  template<typename DelayLineType>
  inline void RenderSplitGrains(
      const DelayLineType* delay_line, FloatFrame* out, int n) {
    GrainKernelJob job[num_grains];
    int16_t scratch[kGrainKernelScratchSize * DelayLineType::NUM_CHANNELS];
    int num_jobs = 0;
    num_live_split_grains_ = 0;
    const float inv_span = n > 1 ? 1.0f / float(n - 1) : 0.0f;
    for (int i = 0; i < num_split_grains_; ++i) {
      DelayGrain* grain = split_grain_[i];
      if (grain->done()) {
        continue;
      }
      if (grain->PrepareSegment(
          delay_line, n, inv_span, scratch, &job[num_jobs])) {
        num_jobs += QueueJob<DelayLineType>(job[num_jobs], out, n);
      } else {
        live_split_grain_[num_live_split_grains_++] = grain;
      }
    }
    RenderJobs<DelayLineType>(job, num_jobs, out, n);
  }
  
  // Renders the job now when it uses the scratch memory. Returns the number of
  // jobs left for later.
  template<typename DelayLineType>
  static inline int QueueJob(const GrainKernelJob& job, FloatFrame* out, int n) {
    if (job.in_scratch) {
      RenderGrainKernel<DelayLineType::NUM_CHANNELS>(job, out, n);
      return 0;
    }
    return 1;
  }
  
  template<typename DelayLineType>
  inline void RenderJobs(
      const GrainKernelJob* job, int num_jobs, FloatFrame* out, int n) {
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

      // One random draw after the other, in this order.
      const float position = p.time.value() * float(max_delay) + float(safety);
      const float speed = p.pitch.pitch_value(p.pitch_scale);
      const float shape = p.shape.value();
      UpdateGrainLife();

      new_grain()->Start(
          delay_line,
          position,
          reverse ? -speed : speed,
          LimitGrainDuration(
              ComputeGrainDuration(duration),
              GrainEnvelope::AttackShare(shape)),
          shape,
          amplitude, pan,
          trigger.fractional_sample);
      SortGrainList(p.monophonic_mode);
    }
  }
  
  // Grains rendered by the kernel for the whole span, and by the stock code.
  DelayGrain* whole_grain_[num_grains];
  int num_whole_grains_;
  DelayGrain* live_grain_[num_grains];
  int num_live_grains_;
  
  // Grains rendered from one trigger to the next, and those among them which
  // need the stock code until then.
  bool split_[num_grains];
  DelayGrain* split_grain_[num_grains];
  int num_split_grains_;
  DelayGrain* live_split_grain_[num_grains];
  int num_live_split_grains_;

  DISALLOW_COPY_AND_ASSIGN(DelayGranularPlayer);
};

}  // namespace beads

#endif  // BEADS_DSP_DELAY_GRANULAR_PLAYER_H_
