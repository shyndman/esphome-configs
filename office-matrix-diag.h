#pragma once

#include <array>
#include <cinttypes>
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_check.h"
#include "esp_private/periph_ctrl.h"
#include "hal/parlio_ll.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace office_matrix_diag {

struct DmaSnapshot {
  uint32_t nodes;
  uint32_t bytes;
  uint32_t oe_words;
  uint32_t rgb_words;
  uint32_t latch_words;
  uint32_t clock_words;
  uint32_t descriptor;
  uint32_t fifo;
  bool parked;
  bool advancing;
  bool ready;
};

struct PulseSnapshot {
  uint32_t window_us;
  int clock_edges;
  int latch_edges;
  int oe_edges;
  int clock_level;
  int latch_level;
  int oe_level;
};

// Observe the output pads without replacing their PARLIO output routing.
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
    ESP_LOGI("matrix_rearm", "Armed: two consecutive blank-output samples permit one TX-only rearm per boot");
  }

  // Returns true once, so the YAML script can rearm and wait asynchronously.
  bool sample(const DmaSnapshot &dma) {
    const PulseSnapshot pulses = measure_();
    log_pulses_("current", pulses);
    log_retained();

    if (attempted_) {
      return false;
    }

    const bool blank = matches_failure_(dma, pulses);
    consecutive_failures_ = blank ? consecutive_failures_ + 1 : 0;
    if (!blank) {
      return false;
    }

    ESP_LOGW("matrix_rearm", "Blank-output signature %" PRIu32 "/%" PRIu32,
             consecutive_failures_, CONFIRMATIONS);
    if (consecutive_failures_ < CONFIRMATIONS) {
      return false;
    }

    attempted_ = true;
    fault_uptime_ms_ = esphome::millis();
    fault_dma_ = dma;
    before_ = pulses;
    before_start_ = PARL_IO.tx_start_cfg.val;
    before_config_ = PARL_IO.tx_genrl_cfg.val;
    before_clock_ = HP_SYS_CLKRST.peri_clk_ctrl118.val;
    log_retained();
    return true;
  }

  void rearm_tx() {
    ESP_LOGW("matrix_rearm", "Rearming TX start only; DMA, FIFO, buffers and panel power unchanged");
    // The captured failure leaves TX_START high. Let the running core see
    // it low for a full microsecond before presenting a new rising edge.
    constexpr uint32_t TX_START_LOW_US = 1;
    parlio_ll_tx_start(&PARL_IO, false);
    esphome::delayMicroseconds(TX_START_LOW_US);

    // Follow IDF's ordering for assertion: stop the core clock, assert start,
    // then resume the clock. No peripheral reset, FIFO reset or DMA restart.
    PERIPH_RCC_ATOMIC() {
      parlio_ll_tx_enable_clock(&PARL_IO, false);
      parlio_ll_tx_start(&PARL_IO, true);
      parlio_ll_tx_enable_clock(&PARL_IO, true);
    }
  }

  void finish_rearm() {
    after_ = measure_();
    finished_ = true;
    restored_ = after_.clock_edges > 0 && after_.latch_edges > 0 && after_.oe_edges > 0;
    ESP_LOGW("matrix_rearm", "TX-only rearm result: pulses_restored=%s; no further automatic attempts this boot",
             restored_ ? "YES" : "NO");
    log_retained();
  }

  void log_retained() const {
    if (!attempted_) {
      ESP_LOGI("matrix_rearm", "State=armed confirmations=%" PRIu32 "/%" PRIu32,
               consecutive_failures_, CONFIRMATIONS);
      return;
    }

    ESP_LOGW("matrix_rearm", "Retained fault: uptime_ms=%" PRIu32 " nodes=%" PRIu32 " bytes=%" PRIu32
             " oe0=%" PRIu32 " rgb=%" PRIu32 " lat=%" PRIu32 " clk=%" PRIu32
             " dscr=0x%08" PRIx32 " fifo=0x%08" PRIx32 " parked=%d advancing=%d ready=%d"
             " tx_start=0x%08" PRIx32 " tx_config=0x%08" PRIx32 " tx_clock=0x%08" PRIx32,
             fault_uptime_ms_, fault_dma_.nodes, fault_dma_.bytes, fault_dma_.oe_words, fault_dma_.rgb_words,
             fault_dma_.latch_words, fault_dma_.clock_words, fault_dma_.descriptor, fault_dma_.fifo,
             fault_dma_.parked, fault_dma_.advancing, fault_dma_.ready,
             before_start_, before_config_, before_clock_);
    log_pulses_("retained-before", before_);

    if (finished_) {
      log_pulses_("retained-after", after_);
      ESP_LOGW("matrix_rearm", "Retained result: pulses_restored=%s; automatic rearm spent until reboot",
               restored_ ? "YES" : "NO");
    }
  }

 private:
  static constexpr std::array<int, 3> PINS{47, 46, 48};
  static constexpr uint32_t CONFIRMATIONS = 2;
  static constexpr uint32_t EXPECTED_LATCH_WORDS = 32 * 8;
  static constexpr uint32_t EXPECTED_CLOCK_WORDS = EXPECTED_LATCH_WORDS * 512;

  static bool matches_failure_(const DmaSnapshot &dma, const PulseSnapshot &pulses) {
    return !dma.parked && dma.advancing && dma.latch_words == EXPECTED_LATCH_WORDS &&
           dma.clock_words == EXPECTED_CLOCK_WORDS && dma.oe_words > 0 && dma.rgb_words > 0 &&
           pulses.clock_edges > 0 && pulses.latch_edges == 0 && pulses.oe_edges == 0 && pulses.oe_level == 1;
  }

  PulseSnapshot measure_() {
    // A continuous 32MHz fault clock produces 16000 edges in this window,
    // leaving headroom below PCNT's 32767-edge limit for sampling overhead.
    constexpr uint32_t SAMPLE_US = 500;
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

    return {elapsed, counts[0], counts[1], counts[2], gpio_get_level(GPIO_NUM_47),
            gpio_get_level(GPIO_NUM_46), gpio_get_level(GPIO_NUM_48)};
  }

  static void log_pulses_(const char *label, const PulseSnapshot &pulses) {
    ESP_LOGI("matrix_pulses", "%s window=%" PRIu32 "us rising_edges CLK=%d LAT=%d OE=%d levels=%d/%d/%d",
             label, pulses.window_us, pulses.clock_edges, pulses.latch_edges, pulses.oe_edges,
             pulses.clock_level, pulses.latch_level, pulses.oe_level);
  }

  std::array<pcnt_unit_handle_t, PINS.size()> units_{};
  std::array<pcnt_channel_handle_t, PINS.size()> channels_{};
  uint32_t consecutive_failures_{0};
  bool attempted_{false};
  bool finished_{false};
  bool restored_{false};
  uint32_t fault_uptime_ms_{0};
  DmaSnapshot fault_dma_{};
  PulseSnapshot before_{};
  PulseSnapshot after_{};
  uint32_t before_start_{0};
  uint32_t before_config_{0};
  uint32_t before_clock_{0};
};

inline PulseProbe pulse_probe;

}  // namespace office_matrix_diag
