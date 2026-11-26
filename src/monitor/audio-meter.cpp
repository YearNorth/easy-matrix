// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
#include "monitor/audio-meter.hpp"

#include <util/platform.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace matrix {

namespace {
constexpr uint64_t staleNs = 300'000'000;    // No level for this long: no audio.
constexpr uint64_t holdNs = 1'500'000'000;   // How long a peak stays up.
constexpr float decayDbPerSecond = 24.0f;    // How fast the bar falls, as a hardware meter.
constexpr float silence = -std::numeric_limits<float>::infinity();
} // namespace

std::shared_ptr<AudioMeter> AudioMeter::forSource(obs_source_t *source)
{
  if (!source || !(obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO))
    return nullptr;
  std::shared_ptr<AudioMeter> meter(new AudioMeter);
  for (int c = 0; c < maxChannels; ++c) {
    meter->level_[c] = silence;
    meter->hold_[c] = silence;
    meter->holdSince_[c] = 0;
  }
  meter->volmeter_ = obs_volmeter_create(OBS_FADER_LOG);
  if (!meter->volmeter_)
    return nullptr;
  obs_volmeter_add_callback(meter->volmeter_, volmeterUpdated, meter.get());
  if (!obs_volmeter_attach_source(meter->volmeter_, source))
    return nullptr; // The destructor removes the callback and destroys the volmeter.
  return meter;
}

std::shared_ptr<AudioMeter> AudioMeter::forProgram()
{
  std::shared_ptr<AudioMeter> meter(new AudioMeter);
  for (int c = 0; c < maxChannels; ++c) {
    meter->level_[c] = silence;
    meter->hold_[c] = silence;
    meter->holdSince_[c] = 0;
  }
  meter->program_ = true;
  // Track 1, in the audio output's own format (float planar).
  obs_add_raw_audio_callback(0, nullptr, mixUpdated, meter.get());
  return meter;
}

AudioMeter::~AudioMeter()
{
  // Both removals wait for a callback in progress: nothing reaches this object afterwards.
  if (volmeter_) {
    obs_volmeter_remove_callback(volmeter_, volmeterUpdated, this);
    obs_volmeter_detach_source(volmeter_);
    obs_volmeter_destroy(volmeter_);
  }
  if (program_)
    obs_remove_raw_audio_callback(0, mixUpdated, this);
}

void AudioMeter::volmeterUpdated(void *data, const float[MAX_AUDIO_CHANNELS], const float peak[MAX_AUDIO_CHANNELS],
         const float[MAX_AUDIO_CHANNELS])
{
  auto *self = static_cast<AudioMeter *>(data);
  const int channels = std::min(maxChannels, obs_volmeter_get_nr_channels(self->volmeter_));
  self->update(peak, channels);
}

void AudioMeter::mixUpdated(void *data, size_t, struct audio_data *audio)
{
  auto *self = static_cast<AudioMeter *>(data);
  const audio_t *output = obs_get_audio();
  const int available = output ? int(audio_output_get_channels(output)) : 0;
  const int channels = std::min(maxChannels, available);
  float peak[maxChannels] = {silence, silence};
  for (int c = 0; c < channels; ++c) {
    const auto *samples = reinterpret_cast<const float *>(audio->data[c]);
    if (!samples)
      continue;
    float max = 0.0f;
    for (uint32_t i = 0; i < audio->frames; ++i)
      max = std::max(max, std::fabs(samples[i]));
    peak[c] = max > 0.0f ? 20.0f * std::log10(max) : silence;
  }
  // A mono mix still shows two bars, as the OBS mixer does.
  self->update(peak, channels);
}

void AudioMeter::update(const float *peakDb, int channels)
{
  const uint64_t now = os_gettime_ns();
  const uint64_t last = updated_.exchange(now);
  const float elapsed = last && now > last ? float(now - last) / 1e9f : 0.0f;
  channels_ = channels;
  for (int c = 0; c < channels; ++c) {
    const float peak = peakDb[c];
    const float fallen = level_[c].load() - decayDbPerSecond * elapsed;
    level_[c] = std::isfinite(peak) ? std::max(peak, fallen) : fallen;
    if (!(hold_[c].load() > peak) || now - holdSince_[c].load() > holdNs) {
      hold_[c] = peak;
      holdSince_[c] = now;
    }
  }
}

AudioMeter::Levels AudioMeter::levels() const
{
  Levels result;
  const uint64_t now = os_gettime_ns();
  const uint64_t last = updated_.load();
  if (!last || now - last > staleNs)
    return result; // No audio arriving: the meter shows nothing.
  result.channels = channels_.load();
  for (int c = 0; c < result.channels; ++c) {
    result.level[c] = level_[c].load();
    result.hold[c] = hold_[c].load();
  }
  return result;
}

} // namespace matrix
