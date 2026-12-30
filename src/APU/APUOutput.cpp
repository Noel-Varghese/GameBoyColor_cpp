#include "APU.h"
#include "../Log/logger.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>
#include <cstdio>
#include <string>//for std::string


static const uint32_t kSampleRate = APU::kSampleRate;
static const int kChunkFrames = APU::kChunkFrames;
static const int kBytesPerFrame = 2 * (int)sizeof(float);//one stereo float sample = 8 bytes
static const int kTargetQueueBytes = (int)(kSampleRate / 20) * kBytesPerFrame;// ~50 ms of audio we try to keep waiting in the queue (the cushion)
static const int kMaxQueuedBytes = kTargetQueueBytes * 4;//caps the audio at 76,800 bytes
static const float kMaxRateSkew = 0.01f; // helps keep queue near the target
static const int kPadFrames = (int)(kSampleRate * 30 / 1000);
static const float kSilence[kPadFrames * 2] = {};

uint32_t APU::base_rate() {
  return kSampleRate * 100u / (uint32_t)speed_percent;
}
int APU::target_queue_bytes(){
  return speed_percent < 100 ? kTargetQueueBytes * 2 : kTargetQueueBytes;
}

void APU::flush_audio(){
  if (stream) {
    const int chunk_bytes = out_count * kBytesPerFrame;
    int queue = SDL_GetAudioStreamQueued(stream);
    if (aud_playing && queue == 0) {
      underruns++;
      if (SDL_PutAudioStreamData(stream, kSilence, (int)sizeof(kSilence)))
        queue += (int)sizeof(kSilence);
    }
    avg_queued += ((float)queue - avg_queued) * 0.05f;
    float err = ((float)target_queue_bytes() - avg_queued) / (float)target_queue_bytes();
    if (err > 1.f)
      err = 1.f;
    if (err < -1.f)
      err = -1.f;
    cur_rate = aud_playing
      ? (uint32_t)((float)base_rate() * (1.f + err * kMaxRateSkew))
      : base_rate();
    if (queue + chunk_bytes <= kMaxQueuedBytes) {
      if (!SDL_PutAudioStreamData(stream, out_buffer, chunk_bytes)) {
	 Log_ERROR(std::string("Audio submission failed: ") + SDL_GetError());
      }
      queue += chunk_bytes;
    } else {
      drop++;
    }
    if (!aud_playing && queue >= target_queue_bytes()) {
      SDL_ResumeAudioStreamDevice(stream);
      aud_playing = true;
      avg_queued = (float)queue;
    }
  }
  out_count = 0;
}

void APU::emit_sample(){
  //accumulating audio over time
  float left = sum_lft / (float)sample_cycles;
  float right = sum_rght/ (float)sample_cycles;
  //DC blocking filter
  float out_lft = left - cap_lft;
  float out_rght = right - cap_rght;
  //update capacitor state
  cap_lft = left - out_lft * charge_factor;
  cap_rght = right - out_rght * charge_factor;
  if (out_lft > 1.f)
    out_lft = 1.f;
  else if (out_lft < -1.f)
    out_lft = -1.f;
  if (out_rght > 1.f)
    out_rght = 1.f;
  else if (out_rght < -1.f)
    out_rght = -1.f;
  out_buffer[out_count * 2] = out_lft;
  out_buffer[out_count * 2+1] = out_rght;
  out_count++;
  sum_lft = 0.f;
  sum_rght = 0.f;
  sample_cycles = 0;
#if APU_DEBUG
  if (++dbg_samples % kSampleRate == 0) {
    fprintf(stderr, "[APU] %u samples, %u reg_writes, queued=%d bytes, mix=%.3f/%.3f, rate=%u, underruns=%u, drops=%u\n", (unsigned)dbg_samples, (unsigned)dbg_writes, stream ? SDL_GetAudioStreamQueued(stream) : -1, mix_lft, mix_rght, (unsigned)cur_rate, (unsigned)underruns, (unsigned)drop);
  }
#endif
  //flush the buffer when full
  if(out_count == kChunkFrames) flush_audio();
}

void APU::set_headless(bool on){ headless = on; }

bool APU::open_stream() {
  SDL_AudioSpec spec{};//configure SDL audio
  spec.format = SDL_AUDIO_F32;//sample
  spec.channels = 2;
  spec.freq = (int)kSampleRate;//setting the sample rate
  stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                     nullptr, nullptr);
  if (!stream) {
    Log_WARN(std::string("could not open audio, running without sound") +
             SDL_GetError());
    return false;
  }
  Log_INFO(std::string("audio stream opened: 48000 Hz stereo float"));
  SDL_SetAudioStreamGain(stream, master_gain);
  return true;
}

void APU::use_speaker(bool on) {
  headless = !on;
  if (!on) {
    shutdown();
    return;
  }
  if (stream || !open_stream())
    return;
  cur_rate = base_rate();
  out_count = 0;
  aud_playing = false;
  avg_queued = (float)kTargetQueueBytes;
}

void APU::shutdown() {//closes the audio stream
  if (stream) {
    SDL_DestroyAudioStream(stream);
    stream = nullptr;
  }
}

void APU::set_volume(float v) {
  master_gain = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
  if (stream) SDL_SetAudioStreamGain(stream, master_gain);
}


void APU::rebuffer() {
  if (!stream) return;
  SDL_PauseAudioStreamDevice(stream);
  aud_playing = false;   
}


void APU::set_speed(int percent) {
  if (percent <= 0 || percent == speed_percent)
    return;
  speed_percent = percent;
  cur_rate = base_rate();
  discard();
}

void APU::discard() {
  out_count = 0;
  if (!stream)
    return;
  SDL_PauseAudioStreamDevice(stream);
  SDL_ClearAudioStream(stream);
  aud_playing = false;
}
