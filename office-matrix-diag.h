#pragma once

#include <array>
#include <cinttypes>
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_check.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace office_matrix_diag {

// Observe the existing output pads without replacing their PARLIO output routing.
// PCNT enables input sensing; undo its automatic pull-up immediately.
class PulseProbe {
 public:
  void setup() {
    constexpr int COUNTER_LIMIT = 32767;
    for (size_t i = 0; i < PINS.size(); ++i) {
      pcnt_unit_config_t unit_config{};
      unit_config.low_limit = -COUNTER_LIMIT;
      unit_config.high_limit = COUNTER_LIMIT;
      ESP_ERROR_CHECK(pcnt_new_unit(&unit_config, &units_[i]));

      pcnt_chan_config_t channel_config{};
      channel_config.edge_gpio_num = PINS[i];
      channel_config.level_gpio_num = -1;
      ESP_ERROR_CHECK(pcnt_new_channel(units_[i], &channel_config, &channels_[i]));
      ESP_ERROR_CHECK(gpio_pullup_dis(static_cast<gpio_num_t>(PINS[i])));
      ESP_ERROR_CHECK(pcnt_channel_set_edge_action(channels_[i], PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                                  PCNT_CHANNEL_EDGE_ACTION_HOLD));
      ESP_ERROR_CHECK(pcnt_channel_set_level_action(channels_[i], PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                                   PCNT_CHANNEL_LEVEL_ACTION_KEEP));
      ESP_ERROR_CHECK(pcnt_unit_enable(units_[i]));
    }

    ESP_LOGI("matrix_pulses", "Observing CLK=47 LAT=46 OE=48 using PCNT; output routing unchanged");
  }

  void sample() {
    constexpr uint32_t SAMPLE_US = 1000;
    for (auto unit : units_) {
      ESP_ERROR_CHECK(pcnt_unit_clear_count(unit));
      ESP_ERROR_CHECK(pcnt_unit_start(unit));
    }

    const uint32_t start = esphome::micros();
    esphome::delayMicroseconds(SAMPLE_US);
    for (auto unit : units_) {
      ESP_ERROR_CHECK(pcnt_unit_stop(unit));
    }
    const uint32_t elapsed = esphome::micros() - start;

    std::array<int, PINS.size()> counts{};
    for (size_t i = 0; i < units_.size(); ++i) {
      ESP_ERROR_CHECK(pcnt_unit_get_count(units_[i], &counts[i]));
    }

    ESP_LOGI("matrix_pulses", "window=%" PRIu32 "us rising_edges CLK=%d LAT=%d OE=%d levels=%d/%d/%d",
             elapsed, counts[0], counts[1], counts[2], gpio_get_level(GPIO_NUM_47),
             gpio_get_level(GPIO_NUM_46), gpio_get_level(GPIO_NUM_48));
  }

 private:
  static constexpr std::array<int, 3> PINS{47, 46, 48};
  std::array<pcnt_unit_handle_t, PINS.size()> units_{};
  std::array<pcnt_channel_handle_t, PINS.size()> channels_{};
};

inline PulseProbe pulse_probe;

}  // namespace office_matrix_diag
