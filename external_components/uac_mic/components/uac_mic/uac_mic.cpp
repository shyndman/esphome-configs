#include "uac_mic.h"

#ifdef USE_ESP32

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <pcm_convert.h>
#include <usb_device_uac.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace esphome::uac_mic {

ESPHOME_LOG_TAG(TAG, "uac_mic");

static constexpr int64_t HOST_IDLE_TIMEOUT_US = 100000;
static constexpr uint32_t STATS_LOG_INTERVAL_MS = 10000;
static constexpr uint32_t INPUT_READ_WAIT_MS = 2;
static constexpr uint32_t MIN_BUFFER_DURATION_MS = 20;
static constexpr size_t HIGH_WATER_NUMERATOR = 3;
static constexpr size_t HIGH_WATER_DENOMINATOR = 4;
static constexpr size_t TARGET_FILL_NUMERATOR = 1;
static constexpr size_t TARGET_FILL_DENOMINATOR = 2;
static constexpr size_t DISCARD_CHUNK_BYTES = 256;
static constexpr uint8_t BITS_PER_BYTE = 8;
static constexpr uint8_t INPUT_BYTES_PER_SAMPLE = 4;
static constexpr uint8_t Q31_TO_S16_SHIFT = 16;
static constexpr float MIN_GAIN_DB = -24.0f;
static constexpr float MAX_GAIN_DB = 36.0f;
static constexpr float SILENCE_FLOOR_DBFS = -96.0f;
static constexpr double MAX_SAMPLE_SQUARED = 32768.0 * 32768.0;
static constexpr double DB_POWER_SCALE = 10.0;

static size_t align_down(size_t value, size_t alignment) { return (value / alignment) * alignment; }

static size_t align_up(size_t value, size_t alignment) { return ((value + alignment - 1) / alignment) * alignment; }

static float ratio_to_dbfs(double normalized_squared) {
  if (normalized_squared <= 0.0) {
    return SILENCE_FLOOR_DBFS;
  }

  const float db = static_cast<float>(DB_POWER_SCALE * std::log10(normalized_squared));
  return std::max(db, SILENCE_FLOOR_DBFS);
}

void UacMic::setup() {
  const audio::AudioStreamInfo input_info = this->mic_source_->get_audio_stream_info();
  this->channels_ = input_info.get_channels();
  this->input_frame_bytes_ = input_info.frames_to_bytes(1);
  this->output_bytes_per_sample_ = this->output_bits_per_sample_ / BITS_PER_BYTE;
  this->output_stream_info_ =
      audio::AudioStreamInfo(this->output_bits_per_sample_, this->channels_, input_info.get_sample_rate());
  this->frame_bytes_ = this->output_stream_info_.frames_to_bytes(1);

  const uint32_t duration_ms = std::max(this->buffer_duration_ms_, MIN_BUFFER_DURATION_MS);
  this->buffer_bytes_ = align_up(this->output_stream_info_.ms_to_bytes(duration_ms), this->frame_bytes_);
  this->high_water_bytes_ =
      align_down((this->buffer_bytes_ * HIGH_WATER_NUMERATOR) / HIGH_WATER_DENOMINATOR, this->frame_bytes_);
  this->target_fill_bytes_ =
      align_down((this->buffer_bytes_ * TARGET_FILL_NUMERATOR) / TARGET_FILL_DENOMINATOR, this->frame_bytes_);

  ESP_LOGI(TAG, "Initializing UAC microphone (%u Hz, %u-bit, %u ch, ring buffer %u bytes)",
           this->output_stream_info_.get_sample_rate(), this->output_stream_info_.get_bits_per_sample(),
           this->output_stream_info_.get_channels(), static_cast<unsigned>(this->buffer_bytes_));

  this->ring_buffer_ =
      ring_buffer::RingBuffer::create(this->buffer_bytes_, ring_buffer::RingBuffer::MemoryPreference::INTERNAL_FIRST);
  if (this->ring_buffer_ == nullptr) {
    ESP_LOGE(TAG, "Failed to allocate %u-byte ring buffer", static_cast<unsigned>(this->buffer_bytes_));
    this->mark_failed();
    return;
  }

  this->mic_source_->add_data_callback(
      [this](const microphone::AudioCapture &capture) { this->on_microphone_data_(capture); });

  uac_device_config_t uac_config{};
  uac_config.skip_tinyusb_init = false;
  uac_config.output_cb = nullptr;
  uac_config.input_cb = &UacMic::uac_input_cb_;
  uac_config.set_mute_cb = nullptr;
  uac_config.set_volume_cb = nullptr;
  uac_config.cb_ctx = this;

  const esp_err_t err = uac_device_init(&uac_config);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "uac_device_init failed: %s", esp_err_to_name(err));
    this->mark_failed();
    return;
  }

  this->last_level_publish_ms_ = millis();
  this->mic_source_->start();
  this->publish_initial_states_();
  ESP_LOGI(TAG, "Continuous microphone capture started; waiting for USB host capture");
}

void UacMic::publish_initial_states_() {
#ifdef USE_BINARY_SENSOR
  if (this->host_active_binary_sensor_ != nullptr) {
    this->host_active_binary_sensor_->publish_state(false);
  }
#endif
#ifdef USE_SENSOR
  if (this->audio_rms_sensor_ != nullptr) {
    this->audio_rms_sensor_->publish_state(NAN);
  }
  if (this->audio_peak_sensor_ != nullptr) {
    this->audio_peak_sensor_->publish_state(NAN);
  }
#endif
#ifdef USE_SWITCH
  if (this->mute_switch_ != nullptr) {
    this->mute_switch_->publish_state(false);
  }
#endif
#ifdef USE_NUMBER
  if (this->gain_number_ != nullptr) {
    this->gain_number_->publish_state(this->gain_db_);
  }
#endif
}

void UacMic::dump_config() {
  ESP_LOGCONFIG(TAG,
                "UAC Microphone:\n"
                "  USB Identity: %04X:%04X (%s / %s / %s)\n"
                "  Format: %u Hz, %u-bit, %u ch\n"
                "  Ring Buffer: %u bytes (%u ms)\n"
                "  Gain: %.1f dB",
                this->vendor_id_, this->product_id_, this->manufacturer_, this->product_, this->serial_number_,
                this->output_stream_info_.get_sample_rate(), this->output_stream_info_.get_bits_per_sample(),
                this->output_stream_info_.get_channels(), static_cast<unsigned>(this->buffer_bytes_),
                this->buffer_duration_ms_, this->gain_db_);
#ifdef USE_BINARY_SENSOR
  LOG_BINARY_SENSOR("  ", "Host Active", this->host_active_binary_sensor_);
#endif
#ifdef USE_SENSOR
  LOG_SENSOR("  ", "Audio RMS", this->audio_rms_sensor_);
  LOG_SENSOR("  ", "Audio Peak", this->audio_peak_sensor_);
#endif
#ifdef USE_SWITCH
  LOG_SWITCH("  ", "Mute", this->mute_switch_);
#endif
#ifdef USE_NUMBER
  LOG_NUMBER("  ", "Gain", this->gain_number_);
#endif
}

void UacMic::set_muted(bool muted) {
  const bool previous = this->muted_.exchange(muted, std::memory_order_relaxed);
  if (previous != muted) {
    ESP_LOGI(TAG, "Microphone %s", muted ? "muted" : "unmuted");
  }
}

void UacMic::set_gain_db(float gain_db) {
  if (std::isnan(gain_db)) {
    ESP_LOGW(TAG, "Ignoring NaN gain value");
    return;
  }

  const float clamped = std::clamp(gain_db, MIN_GAIN_DB, MAX_GAIN_DB);
  const esp_audio_libs::gain::LinearGain linear = esp_audio_libs::gain::db_to_linear_gain(clamped);

  portENTER_CRITICAL(&this->gain_mux_);
  this->linear_gain_ = linear;
  portEXIT_CRITICAL(&this->gain_mux_);

  this->gain_db_ = clamped;
  ESP_LOGI(TAG, "Microphone gain set to %.1f dB", clamped);
}

void UacMic::loop() {
  const int64_t now_us = esp_timer_get_time();
  const int64_t last_read_us = this->last_host_read_us_.load(std::memory_order_relaxed);
  const bool active = last_read_us != 0 && (now_us - last_read_us) <= HOST_IDLE_TIMEOUT_US;

  if (!active && this->host_active_.load(std::memory_order_relaxed)) {
    this->host_active_.store(false, std::memory_order_relaxed);
    this->stream_primed_.store(false, std::memory_order_relaxed);
  }

  const uint32_t now_ms = millis();
  this->update_host_active_state_(active, now_ms);
  this->publish_audio_levels_if_due_(active, now_ms);
  this->log_bridge_stats_if_due_(now_ms);
}

void UacMic::update_host_active_state_(bool active, uint32_t now_ms) {
  if (active == this->logged_host_active_) {
    return;
  }

  this->logged_host_active_ = active;
  ESP_LOGI(TAG, active ? "USB host opened audio capture stream" : "USB host closed audio capture stream");

#ifdef USE_BINARY_SENSOR
  if (this->host_active_binary_sensor_ != nullptr) {
    this->host_active_binary_sensor_->publish_state(active);
  }
#endif

  this->reset_level_accumulators_();
  this->last_level_publish_ms_ = now_ms;

#ifdef USE_SENSOR
  if (!active) {
    if (this->audio_rms_sensor_ != nullptr) {
      this->audio_rms_sensor_->publish_state(NAN);
    }
    if (this->audio_peak_sensor_ != nullptr) {
      this->audio_peak_sensor_->publish_state(NAN);
    }
  }
#endif
}

void UacMic::publish_audio_levels_if_due_(bool active, uint32_t now_ms) {
  if (!active || !this->has_level_sensors_()) {
    return;
  }
  if (now_ms - this->last_level_publish_ms_ < this->level_measurement_duration_ms_) {
    return;
  }

  this->last_level_publish_ms_ = now_ms;

  portENTER_CRITICAL(&this->level_mux_);
  const uint64_t squared_sum = this->level_squared_sum_;
  const uint32_t peak_squared = this->level_peak_squared_;
  const uint32_t sample_count = this->level_sample_count_;
  this->level_squared_sum_ = 0;
  this->level_peak_squared_ = 0;
  this->level_sample_count_ = 0;
  portEXIT_CRITICAL(&this->level_mux_);

  if (sample_count == 0) {
    return;
  }

  const double mean_norm_sq =
      (static_cast<double>(squared_sum) / MAX_SAMPLE_SQUARED) / static_cast<double>(sample_count);
  const double peak_norm_sq = static_cast<double>(peak_squared) / MAX_SAMPLE_SQUARED;

#ifdef USE_SENSOR
  if (this->audio_rms_sensor_ != nullptr) {
    this->audio_rms_sensor_->publish_state(ratio_to_dbfs(mean_norm_sq));
  }
  if (this->audio_peak_sensor_ != nullptr) {
    this->audio_peak_sensor_->publish_state(ratio_to_dbfs(peak_norm_sq));
  }
#endif
}

void UacMic::log_bridge_stats_if_due_(uint32_t now_ms) {
  if (now_ms - this->last_stats_log_ms_ < STATS_LOG_INTERVAL_MS) {
    return;
  }
  this->last_stats_log_ms_ = now_ms;

  const uint32_t overflows = this->overflow_drops_.exchange(0, std::memory_order_relaxed);
  const uint32_t underruns = this->underrun_events_.exchange(0, std::memory_order_relaxed);
  const uint32_t trimmed = this->drift_trimmed_bytes_.exchange(0, std::memory_order_relaxed);

  if (overflows > 0 || underruns > 0) {
    ESP_LOGW(TAG, "Audio bridge stats (10s): overflows=%u, underruns=%u, drift_trimmed_bytes=%u", overflows,
             underruns, trimmed);
  } else if (trimmed > 0) {
    ESP_LOGD(TAG, "Clock drift trim (10s): discarded %u bytes to bound latency", trimmed);
  }
}

void UacMic::on_microphone_data_(const microphone::AudioCapture &capture) {
  const int64_t last_read_us = this->last_host_read_us_.load(std::memory_order_relaxed);
  if (last_read_us == 0 || (esp_timer_get_time() - last_read_us) > HOST_IDLE_TIMEOUT_US) {
    return;
  }

  const size_t frames = capture.data.size() / this->input_frame_bytes_;
  if (frames == 0) {
    return;
  }

  const size_t total_samples = frames * this->channels_;
  if (this->muted_.load(std::memory_order_relaxed)) {
    if (this->has_level_sensors_()) {
      this->accumulate_level_silence_(total_samples);
    }
    return;
  }

  portENTER_CRITICAL(&this->gain_mux_);
  const esp_audio_libs::gain::LinearGain linear_gain = this->linear_gain_;
  portEXIT_CRITICAL(&this->gain_mux_);

  const size_t out_bytes = frames * this->frame_bytes_;
  this->convert_buffer_.resize(out_bytes);
  esp_audio_libs::pcm_convert::copy_frames_with_gain(
      capture.data.data(), this->convert_buffer_.data(), INPUT_BYTES_PER_SAMPLE, this->channels_,
      this->output_bytes_per_sample_, nullptr, this->channels_, linear_gain, static_cast<uint32_t>(frames));

  if (this->has_level_sensors_()) {
    this->accumulate_level_samples_(this->convert_buffer_.data(), total_samples);
  }

  const size_t written =
      this->ring_buffer_->write_without_replacement(this->convert_buffer_.data(), out_bytes, 0, false);
  if (written < out_bytes) {
    this->overflow_drops_.fetch_add(1, std::memory_order_relaxed);
  }
}

void UacMic::reset_level_accumulators_() {
  portENTER_CRITICAL(&this->level_mux_);
  this->level_squared_sum_ = 0;
  this->level_peak_squared_ = 0;
  this->level_sample_count_ = 0;
  portEXIT_CRITICAL(&this->level_mux_);
}

void UacMic::accumulate_level_samples_(const uint8_t *data, size_t sample_count) {
  uint64_t chunk_sum_sq = 0;
  uint32_t chunk_peak_sq = 0;
  const size_t step = this->output_bytes_per_sample_;

  for (size_t i = 0; i < sample_count; ++i) {
    const int32_t q31 = audio::unpack_audio_sample_to_q31(data + i * step, step);
    const int32_t s16 = q31 >> Q31_TO_S16_SHIFT;
    const uint32_t sq = static_cast<uint32_t>(s16 * s16);
    chunk_sum_sq += sq;
    chunk_peak_sq = std::max(chunk_peak_sq, sq);
  }

  portENTER_CRITICAL(&this->level_mux_);
  this->level_squared_sum_ += chunk_sum_sq;
  this->level_peak_squared_ = std::max(this->level_peak_squared_, chunk_peak_sq);
  this->level_sample_count_ += static_cast<uint32_t>(sample_count);
  portEXIT_CRITICAL(&this->level_mux_);
}

void UacMic::accumulate_level_silence_(size_t sample_count) {
  portENTER_CRITICAL(&this->level_mux_);
  this->level_sample_count_ += static_cast<uint32_t>(sample_count);
  portEXIT_CRITICAL(&this->level_mux_);
}

bool UacMic::has_level_sensors_() const {
#ifdef USE_SENSOR
  return this->audio_rms_sensor_ != nullptr || this->audio_peak_sensor_ != nullptr;
#else
  return false;
#endif
}

size_t UacMic::discard_from_ring_buffer_(size_t bytes_to_discard) {
  uint8_t scratch[DISCARD_CHUNK_BYTES];
  const size_t chunk_limit = align_down(sizeof(scratch), this->frame_bytes_);
  size_t discarded_total = 0;

  while (bytes_to_discard > 0) {
    const size_t chunk = std::min(bytes_to_discard, chunk_limit);
    const size_t got = this->ring_buffer_->read(scratch, chunk, 0);
    if (got == 0) {
      break;
    }
    discarded_total += got;
    bytes_to_discard -= got;
  }

  return discarded_total;
}

void UacMic::trim_backlog_if_needed_() {
  const size_t available = this->ring_buffer_->available();
  if (available <= this->high_water_bytes_) {
    return;
  }

  const size_t to_discard = align_down(available - this->target_fill_bytes_, this->frame_bytes_);
  const size_t discarded_total = this->discard_from_ring_buffer_(to_discard);
  if (discarded_total > 0) {
    this->drift_trimmed_bytes_.fetch_add(static_cast<uint32_t>(discarded_total), std::memory_order_relaxed);
  }
}

void UacMic::drain_ring_buffer_() {
  const size_t available = this->ring_buffer_->available();
  if (available == 0) {
    return;
  }

  this->discard_from_ring_buffer_(available);
}

esp_err_t UacMic::read_for_uac_(uint8_t *buf, size_t len, size_t *bytes_read) {
  this->last_host_read_us_.store(esp_timer_get_time(), std::memory_order_relaxed);
  this->host_active_.store(true, std::memory_order_relaxed);

  if (this->muted_.load(std::memory_order_relaxed)) {
    this->stream_primed_.store(false, std::memory_order_relaxed);
    this->drain_ring_buffer_();
    std::memset(buf, 0, len);
    *bytes_read = len;
    return ESP_OK;
  }

  this->trim_backlog_if_needed_();

  const size_t request_bytes = align_down(len, this->frame_bytes_);
  const size_t got = this->ring_buffer_->read(buf, request_bytes, pdMS_TO_TICKS(INPUT_READ_WAIT_MS));

  if (got > 0) {
    this->stream_primed_.store(true, std::memory_order_relaxed);
  }

  if (got < len) {
    std::memset(buf + got, 0, len - got);
    if (this->stream_primed_.load(std::memory_order_relaxed)) {
      this->underrun_events_.fetch_add(1, std::memory_order_relaxed);
    }
  }

  *bytes_read = len;
  return ESP_OK;
}

esp_err_t UacMic::uac_input_cb_(uint8_t *buf, size_t len, size_t *bytes_read, void *cb_ctx) {
  return static_cast<UacMic *>(cb_ctx)->read_for_uac_(buf, len, bytes_read);
}

}  // namespace esphome::uac_mic

#endif  // USE_ESP32
