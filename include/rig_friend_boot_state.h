#pragma once

#include <cstdint>
#include <ctime>

#include <esp_attr.h>
#include <esp_system.h>

namespace rig_friend {

// RTC no-init memory survives software resets (OTA, restart, crash, watchdog)
// and clears when Rig removes power. The marker tells a saved state from the
// garbage left in that memory after a power-on.
struct SavedBootState {
  uint32_t marker;
  time_t last_reset_epoch;
  bool boot_completed;
};

inline constexpr uint32_t SAVED_BOOT_STATE_MARKER = 0x52494742;  // "RIGB"

RTC_NOINIT_ATTR static SavedBootState saved_boot_state;

// Restores the saved boot unless Rig powered the ESP on, which means Rig's
// own power just came on and a new boot is starting.
inline bool restore_boot_state(time_t &last_reset_epoch, bool &boot_completed) {
  if (esp_reset_reason() == ESP_RST_POWERON || saved_boot_state.marker != SAVED_BOOT_STATE_MARKER) {
    return false;
  }

  last_reset_epoch = saved_boot_state.last_reset_epoch;
  boot_completed = saved_boot_state.boot_completed;
  return true;
}

inline void save_boot_state(time_t last_reset_epoch, bool boot_completed) {
  saved_boot_state.last_reset_epoch = last_reset_epoch;
  saved_boot_state.boot_completed = boot_completed;
  saved_boot_state.marker = SAVED_BOOT_STATE_MARKER;
}

// A boot whose start time is not resolved yet has nothing worth restoring.
inline void forget_boot_state() { saved_boot_state.marker = 0; }

}  // namespace rig_friend
