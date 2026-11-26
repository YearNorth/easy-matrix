// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
// Audio levels for a VU meter. A source's meter is OBS's own volmeter, as in the OBS mixer (after
// the source's volume); Program's meter reads the mix of track 1, what goes out. Levels arrive on
// the audio thread and are read by the graphics thread, through atomics only.
#pragma once
#include <obs.h>

#include <atomic>
#include <cstdint>
#include <memory>

namespace matrix {

class AudioMeter {
public:
  static constexpr int maxChannels = 2;
  struct Levels {
    int channels = 0;                 // 0: no audio is arriving.
    float level[maxChannels] = {};    // dBFS, with a falling decay.
    float hold[maxChannels] = {};     // Peak held for a moment, dBFS.
  };

  // Null when the source has no audio.
  static std::shared_ptr<AudioMeter> forSource(obs_source_t *source);
  static std::shared_ptr<AudioMeter> forProgram();
  ~AudioMeter();
  AudioMeter(const AudioMeter &) = delete;
  AudioMeter &operator=(const AudioMeter &) = delete;

  Levels levels() const; // Any thread.

private:
  AudioMeter() = default;
  void update(const float *peakDb, int channels); // Audio thread.
  static void volmeterUpdated(void *data, const float magnitude[MAX_AUDIO_CHANNELS],
            const float peak[MAX_AUDIO_CHANNELS], const float inputPeak[MAX_AUDIO_CHANNELS]);
  static void mixUpdated(void *data, size_t mix, struct audio_data *audio);

  obs_volmeter_t *volmeter_ = nullptr;
  bool program_ = false;
  std::atomic<int> channels_{0};
  std::atomic<uint64_t> updated_{0};
  std::atomic<float> level_[maxChannels];
  std::atomic<float> hold_[maxChannels];
  std::atomic<uint64_t> holdSince_[maxChannels];
};

} // namespace matrix
