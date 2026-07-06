#pragma once

#include "esphome/core/component.h"
#include "esphome/components/switch/switch.h"

#ifdef USE_ESP_IDF

#include <driver/i2s_common.h>
#include <driver/i2s_pdm.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace esphome {
namespace am_tx {

class AmTxSwitch : public switch_::Switch, public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;

  void set_dout_pin(uint8_t pin) { this->dout_pin_ = pin; }
  void set_clk_pin(uint8_t pin) { this->clk_pin_ = pin; }
  void set_sample_rate(uint32_t rate) { this->sample_rate_ = rate; }
  void set_loop(bool loop) { this->loop_ = loop; }
  void set_pcm_data(const uint8_t *data, size_t len) {
    this->pcm_data_ = data;
    this->pcm_len_ = len;
  }

 protected:
  void write_state(bool state) override;
  static void stream_task(void *param);
  void run_stream_();
  void set_idle_high_();
  void route_to_i2s_();

  uint8_t dout_pin_{0};
  uint8_t clk_pin_{0};
  uint32_t sample_rate_{16000};
  bool loop_{true};

  const uint8_t *pcm_data_{nullptr};
  size_t pcm_len_{0};

  i2s_chan_handle_t tx_handle_{nullptr};
  TaskHandle_t task_handle_{nullptr};
  volatile bool running_{false};
};

}  // namespace am_tx
}  // namespace esphome

#endif  // USE_ESP_IDF
