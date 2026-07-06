#include "am_tx_switch.h"

#ifdef USE_ESP_IDF

#include "esphome/core/log.h"
#include <driver/gpio.h>

namespace esphome {
namespace am_tx {

static const char *const TAG = "am_tx";
static const size_t CHUNK_BYTES = 4096;
static const uint32_t WRITE_TIMEOUT_MS = 1000;

void AmTxSwitch::setup() {
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  esp_err_t err = i2s_new_channel(&chan_cfg, &this->tx_handle_, nullptr);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "i2s_new_channel failed: %s", esp_err_to_name(err));
    this->mark_failed();
    return;
  }

  i2s_pdm_tx_config_t pdm_cfg = {
      .clk_cfg = I2S_PDM_TX_CLK_DEFAULT_CONFIG(this->sample_rate_),
      .slot_cfg = I2S_PDM_TX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
      .gpio_cfg =
          {
              .clk = (gpio_num_t) this->clk_pin_,
              .dout = (gpio_num_t) this->dout_pin_,
              .invert_flags = {.clk_inv = false},
          },
  };

  err = i2s_channel_init_pdm_tx_mode(this->tx_handle_, &pdm_cfg);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "i2s_channel_init_pdm_tx_mode failed: %s", esp_err_to_name(err));
    this->mark_failed();
    return;
  }
  this->set_idle_high_();
}

void AmTxSwitch::write_state(bool state) {
  if (state) {
    if (this->task_handle_ != nullptr) {
      this->publish_state(true);
      return;
    }
    this->running_ = true;
    this->route_to_i2s_();
    i2s_channel_enable(this->tx_handle_);
    xTaskCreatePinnedToCore(&AmTxSwitch::stream_task, "am_tx", 4096, this, 5, &this->task_handle_, 1);
  } else {
    this->running_ = false;
  }
  this->publish_state(state);
}

void AmTxSwitch::stream_task(void *param) {
  auto *self = static_cast<AmTxSwitch *>(param);
  self->run_stream_();
  vTaskDelete(nullptr);
}

void AmTxSwitch::run_stream_() {
  do {
    size_t offset = 0;
    while (offset < this->pcm_len_ && this->running_) {
      size_t chunk = this->pcm_len_ - offset;
      if (chunk > CHUNK_BYTES)
        chunk = CHUNK_BYTES;
      size_t written = 0;
      esp_err_t err = i2s_channel_write(this->tx_handle_, this->pcm_data_ + offset, chunk, &written,
                                        WRITE_TIMEOUT_MS);
      if (err != ESP_OK) {
        ESP_LOGW(TAG, "i2s_channel_write failed: %s", esp_err_to_name(err));
        goto done;
      }
      offset += written;
    }
  } while (this->loop_ && this->running_);

done:
  i2s_channel_disable(this->tx_handle_);
  this->set_idle_high_();
  this->running_ = false;
  this->task_handle_ = nullptr;
}

void AmTxSwitch::set_idle_high_() {
  gpio_reset_pin((gpio_num_t) this->dout_pin_);
  gpio_set_direction((gpio_num_t) this->dout_pin_, GPIO_MODE_OUTPUT);
  gpio_set_level((gpio_num_t) this->dout_pin_, 1);
}

void AmTxSwitch::route_to_i2s_() {
  i2s_pdm_tx_gpio_config_t gpio_cfg = {
      .clk = (gpio_num_t) this->clk_pin_,
      .dout = (gpio_num_t) this->dout_pin_,
      .invert_flags = {.clk_inv = false},
  };
  i2s_channel_reconfig_pdm_tx_gpio(this->tx_handle_, &gpio_cfg);
}

void AmTxSwitch::loop() {
  if (this->state && this->task_handle_ == nullptr && !this->running_) {
    this->publish_state(false);
  }
}

void AmTxSwitch::dump_config() {
  ESP_LOGCONFIG(TAG, "AM TX Switch:");
  ESP_LOGCONFIG(TAG, "  DOUT Pin: GPIO%u", this->dout_pin_);
  ESP_LOGCONFIG(TAG, "  CLK Pin: GPIO%u", this->clk_pin_);
  ESP_LOGCONFIG(TAG, "  Sample Rate: %u Hz", this->sample_rate_);
  ESP_LOGCONFIG(TAG, "  Loop: %s", YESNO(this->loop_));
  ESP_LOGCONFIG(TAG, "  PCM Bytes: %u", (unsigned) this->pcm_len_);
}

}  // namespace am_tx
}  // namespace esphome

#endif  // USE_ESP_IDF
