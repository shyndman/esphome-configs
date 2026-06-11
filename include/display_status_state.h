#pragma once

#include <cstdint>

namespace susan::display {

enum class Status : uint8_t { CONNECTING, WAITING_HAOS, DISCONNECTED, HEALTHY };

inline constexpr const char *ICON_CONNECTING = "\U000F05A9";  // mdi:wifi
inline constexpr const char *ICON_WAITING_HAOS = "\U000F07D0";  // mdi:home-assistant
inline constexpr const char *ICON_DISCONNECTED = "\U000F0319";  // mdi:lan-disconnect

inline constexpr uint32_t MIN_DWELL_MS = 1200;

class StatusMachine {
 public:
  void tick(uint32_t now_ms, bool wifi_up, bool ha_up) {
    if (ha_up) {
      seen_healthy_ = true;
    }

    const Status desired = derive(wifi_up, ha_up);

    if (desired != last_desired_) {
      if (desired != Status::HEALTHY && desired != current_ &&
          (queue_len_ == 0 || queue_[queue_len_ - 1] != desired) &&
          queue_len_ < kQueueMax) {
        queue_[queue_len_++] = desired;
      }
      last_desired_ = desired;
    }

    if (preview_active_ && now_ms - preview_entered_ms_ >= MIN_DWELL_MS) {
      if (preview_index_ + 1 >= kPreviewLen) {
        preview_active_ = false;
      } else {
        preview_index_++;
        preview_entered_ms_ = now_ms;
      }
    }

    const bool dwell_done = current_ == Status::HEALTHY || now_ms - entered_ms_ >= MIN_DWELL_MS;
    if (!dwell_done) {
      return;
    }

    if (queue_len_ > 0) {
      current_ = queue_[0];
      for (uint8_t i = 1; i < queue_len_; i++) {
        queue_[i - 1] = queue_[i];
      }
      queue_len_--;
      entered_ms_ = now_ms;
    } else if (desired == Status::HEALTHY && current_ != Status::HEALTHY) {
      current_ = Status::HEALTHY;
      entered_ms_ = now_ms;
    }
  }

  Status current() const { return preview_active_ ? kPreviewSequence[preview_index_] : current_; }

  void start_preview(uint32_t now_ms) {
    preview_active_ = true;
    preview_index_ = 0;
    preview_entered_ms_ = now_ms;
  }

 private:
  Status derive(bool wifi_up, bool ha_up) const {
    if (ha_up) {
      return Status::HEALTHY;
    }
    if (!wifi_up) {
      return Status::CONNECTING;
    }
    return seen_healthy_ ? Status::DISCONNECTED : Status::WAITING_HAOS;
  }

  static constexpr uint8_t kQueueMax = 4;
  static constexpr Status kPreviewSequence[] = {Status::CONNECTING, Status::WAITING_HAOS,
                                                Status::DISCONNECTED, Status::HEALTHY};
  static constexpr uint8_t kPreviewLen = 4;
  Status current_ = Status::CONNECTING;
  Status last_desired_ = Status::CONNECTING;
  Status queue_[kQueueMax] = {};
  uint8_t queue_len_ = 0;
  uint32_t entered_ms_ = 0;
  bool seen_healthy_ = false;
  bool preview_active_ = false;
  uint8_t preview_index_ = 0;
  uint32_t preview_entered_ms_ = 0;
};

inline StatusMachine &status_machine() {
  static StatusMachine instance;
  return instance;
}

}  // namespace susan::display
