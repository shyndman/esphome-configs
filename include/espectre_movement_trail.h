#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace bedroom_movement {

class MovementTrail {
 public:
  static constexpr int ROWS = 8;
  static constexpr int COLUMNS = 8;
  static constexpr int PIXELS = ROWS * COLUMNS;
  static constexpr uint32_t FADE_MS = 160;
  static constexpr uint32_t HUE_CYCLE_MS = 600000;
  static constexpr int HUE_STEPS = 256;
  static constexpr int INITIAL_HUE = 128;
  static constexpr uint8_t CHANNEL_MAX = 255;
  static constexpr float MS_PER_SECOND = 1000.0f;
  // Diffusion rate in cells squared per second.
  static constexpr float DIFFUSION_RATE = 0.35f;
  // dB/dt = -(TAIL_DECAY_RATE + BRIGHT_DECAY_RATE * B) * B.
  // Bright cells decay quickly. Dim cells retain a slower tail.
  static constexpr float TAIL_DECAY_RATE = 0.1f;
  static constexpr float BRIGHT_DECAY_RATE = 2.5f;
  static constexpr float NEIGHBORS = 4.0f;

  bool add_sample(float score) {
    if (!std::isfinite(score)) {
      *this = MovementTrail{};
      return false;
    }
    sum_ += score;
    ++samples_;
    return true;
  }

  void advance(uint32_t now) {
    if (samples_ == 0) {
      return;
    }
    step(now);
    sample_level_ = sum_ / static_cast<float>(samples_);
    sample_applied_ = 0.0f;
    active_pixel_ = next_pixel_;
    next_pixel_ = (next_pixel_ + 1) % PIXELS;
    fade_started_ = now;
    sum_ = 0.0f;
    samples_ = 0;
  }

  void step(uint32_t now) {
    const uint32_t elapsed = now - last_frame_;
    if (elapsed == 0) {
      return;
    }
    last_frame_ = now;
    const float seconds = static_cast<float>(elapsed) / MS_PER_SECOND;
    const float spread = -std::expm1(-NEIGHBORS * DIFFUSION_RATE * seconds) / NEIGHBORS;
    const float decay = std::exp(-TAIL_DECAY_RATE * seconds);
    const float bright_decay = (BRIGHT_DECAY_RATE / TAIL_DECAY_RATE) * (1.0f - decay);
    const auto &current = fields_[field_];
    auto &next = fields_[1 - field_];
    for (int pixel = 0; pixel < PIXELS; ++pixel) {
      const float mixed = current[pixel] +
                          spread * (neighbor_sum(current, pixel) - NEIGHBORS * current[pixel]);
      next[pixel] = mixed * decay / (1.0f + mixed * bright_decay);
    }
    field_ = 1 - field_;
    const float progress = std::min(static_cast<float>(now - fade_started_) / FADE_MS, 1.0f);
    const float applied = sample_level_ * progress;
    next[active_pixel_] += applied - sample_applied_;
    sample_applied_ = applied;
  }

  uint8_t pixel_intensity(int physical_index) const {
    const int row = physical_index % ROWS;
    const int column = COLUMNS - 1 - physical_index / ROWS;
    const float level = std::clamp(fields_[field_][row * COLUMNS + column], 0.0f, 1.0f);
    return static_cast<uint8_t>(std::round(level * CHANNEL_MAX));
  }

  static uint8_t hue(uint32_t now) {
    return static_cast<uint8_t>(INITIAL_HUE + (now % HUE_CYCLE_MS) * HUE_STEPS / HUE_CYCLE_MS);
  }

 private:
  static float neighbor_sum(const std::array<float, PIXELS> &field, int pixel) {
    const int row = pixel / COLUMNS;
    const int column = pixel % COLUMNS;
    return (row > 0 ? field[pixel - COLUMNS] : field[pixel]) +
           (row < ROWS - 1 ? field[pixel + COLUMNS] : field[pixel]) +
           (column > 0 ? field[pixel - 1] : field[pixel]) +
           (column < COLUMNS - 1 ? field[pixel + 1] : field[pixel]);
  }

  std::array<std::array<float, PIXELS>, 2> fields_{};
  int field_{0};
  float sum_{0.0f};
  uint32_t samples_{0};
  int next_pixel_{0};
  int active_pixel_{0};
  float sample_level_{0.0f};
  float sample_applied_{0.0f};
  uint32_t fade_started_{0};
  uint32_t last_frame_{0};
};

inline MovementTrail movement_trail;

}  // namespace bedroom_movement
