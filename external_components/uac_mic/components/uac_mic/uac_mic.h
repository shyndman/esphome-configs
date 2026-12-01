#pragma once

#ifdef USE_ESP32

#include "esphome/core/defines.h"
#include "esphome/core/component.h"
#include "esphome/components/audio/audio.h"
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#include "esphome/components/microphone/microphone_source.h"
#ifdef USE_NUMBER
#include "esphome/components/number/number.h"
#endif
#include "esphome/components/ring_buffer/ring_buffer.h"
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include <gain.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace esphome::uac_mic {

class UacMic final : public Component {
#ifdef USE_BINARY_SENSOR
  SUB_BINARY_SENSOR(host_active)
#endif
#ifdef USE_SENSOR
  SUB_SENSOR(audio_rms)
  SUB_SENSOR(audio_peak)
#endif
#ifdef USE_SWITCH
  SUB_SWITCH(mute)
#endif
#ifdef USE_NUMBER
  SUB_NUMBER(gain)
#endif

 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::PROCESSOR; }

  void set_microphone_source(microphone::MicrophoneSource *mic_source) { this->mic_source_ = mic_source; }
  void set_output_bits_per_sample(uint8_t bits_per_sample) { this->output_bits_per_sample_ = bits_per_sample; }
  void set_buffer_duration_ms(uint32_t buffer_duration_ms) { this->buffer_duration_ms_ = buffer_duration_ms; }
  void set_level_measurement_duration_ms(uint32_t duration_ms) { this->level_measurement_duration_ms_ = duration_ms; }
  void set_usb_identity(uint16_t vendor_id, uint16_t product_id, const char *manufacturer, const char *product,
                        const char *serial_number) {
    this->vendor_id_ = vendor_id;
    this->product_id_ = product_id;
    this->manufacturer_ = manufacturer;
    this->product_ = product;
    this->serial_number_ = serial_number;
  }

  void set_muted(bool muted);
  void set_gain_db(float gain_db);

 protected:
  void publish_initial_states_();
  void update_host_active_state_(bool active, uint32_t now_ms);
  void publish_audio_levels_if_due_(bool active, uint32_t now_ms);
  void log_bridge_stats_if_due_(uint32_t now_ms);
  void on_microphone_data_(const microphone::AudioCapture &capture);
  esp_err_t read_for_uac_(uint8_t *buf, size_t len, size_t *bytes_read);
  size_t discard_from_ring_buffer_(size_t bytes_to_discard);
  void trim_backlog_if_needed_();
  void drain_ring_buffer_();
  void reset_level_accumulators_();
  void accumulate_level_samples_(const uint8_t *data, size_t sample_count);
  void accumulate_level_silence_(size_t sample_count);
  bool has_level_sensors_() const;

  static esp_err_t uac_input_cb_(uint8_t *buf, size_t len, size_t *bytes_read, void *cb_ctx);

  microphone::MicrophoneSource *mic_source_{nullptr};
  std::unique_ptr<ring_buffer::RingBuffer> ring_buffer_;
  std::vector<uint8_t> convert_buffer_;

  uint32_t buffer_duration_ms_{100};
  uint8_t output_bits_per_sample_{16};
  uint8_t output_bytes_per_sample_{2};
  uint8_t channels_{1};
  size_t input_frame_bytes_{4};
  size_t frame_bytes_{2};
  size_t buffer_bytes_{0};
  size_t high_water_bytes_{0};
  size_t target_fill_bytes_{0};
  audio::AudioStreamInfo output_stream_info_{};

  uint16_t vendor_id_{0x303A};
  uint16_t product_id_{0x8000};
  const char *manufacturer_{""};
  const char *product_{""};
  const char *serial_number_{""};

  std::atomic<int64_t> last_host_read_us_{0};
  std::atomic<bool> host_active_{false};
  std::atomic<bool> stream_primed_{false};
  std::atomic<bool> muted_{false};
  std::atomic<uint32_t> overflow_drops_{0};
  std::atomic<uint32_t> underrun_events_{0};
  std::atomic<uint32_t> drift_trimmed_bytes_{0};

  float gain_db_{0.0f};
  esp_audio_libs::gain::LinearGain linear_gain_{};
  portMUX_TYPE gain_mux_ = portMUX_INITIALIZER_UNLOCKED;

  uint32_t level_measurement_duration_ms_{1000};
  uint32_t last_level_publish_ms_{0};
  portMUX_TYPE level_mux_ = portMUX_INITIALIZER_UNLOCKED;
  uint64_t level_squared_sum_{0};
  uint32_t level_peak_squared_{0};
  uint32_t level_sample_count_{0};

  bool logged_host_active_{false};
  uint32_t last_stats_log_ms_{0};
};

}  // namespace esphome::uac_mic

#endif  // USE_ESP32
