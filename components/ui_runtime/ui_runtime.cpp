#include "ui_runtime.h"

#include "esphome/core/application.h"
#include "esphome/core/log.h"

#ifdef USE_ESP32
#include "esp_heap_caps.h"
#endif

namespace esphome::ui_runtime {

static const char *const TAG = "ui_runtime";

namespace {

constexpr int32_t SCREEN_MARGIN = 32;
constexpr int32_t SLIDER_WIDTH = 560;
constexpr int32_t SLIDER_HEIGHT = 48;
constexpr int32_t KNOB_PADDING = 16;
constexpr int32_t VALUE_LABEL_OFFSET = -120;
constexpr int32_t SLIDER_MINIMUM = 0;
constexpr int32_t SLIDER_MAXIMUM = 100;
constexpr int32_t SLIDER_INITIAL_VALUE = 50;
constexpr uint32_t MEMORY_REPORT_INTERVAL_MS = 10000;
constexpr int32_t ANIMATION_SIZE = 64;
constexpr int32_t ANIMATION_Y = 240;
constexpr uint32_t ANIMATION_DURATION_MS = 1000;
constexpr uint32_t BACKGROUND_COLOR = 0xF3F4F6;
constexpr uint32_t TRACK_COLOR = 0xCBD5E1;
constexpr uint32_t SLIDER_COLOR = 0xF43F5E;
constexpr uint32_t TEXT_COLOR = 0x111827;

}  // namespace

void UiRuntime::setup() {
  if (this->lvgl_->is_failed()) {
    ESP_LOGE(TAG, "LVGL initialization failed; stopping the headunit demo");
    this->mark_failed(LOG_STR("LVGL initialization failed"));
    return;
  }

  this->log_memory_("before demo");
  this->create_demo_();
  this->start_animation_();
  lv_sysmon_show_performance(this->lvgl_->get_disp());
  this->touchscreen_->register_listener(this);
  lv_display_add_event_cb(
      this->lvgl_->get_disp(),
      [](lv_event_t *event) {
        auto *runtime = static_cast<UiRuntime *>(lv_event_get_user_data(event));
        runtime->rendered_frames_++;
      },
      LV_EVENT_REFR_READY, this);

  this->log_memory_("demo created");
  this->set_interval("memory", MEMORY_REPORT_INTERVAL_MS, [this]() { this->log_memory_("running"); });

  ESP_LOGI(TAG, "Standard LVGL slider ready; native touch handling remains enabled during takeover");
}

void UiRuntime::create_demo_() {
  auto *screen = this->lvgl_->get_screen_active();
  lv_obj_set_scrollable(screen, false);
  lv_obj_set_style_bg_color(screen, lv_color_hex(BACKGROUND_COLOR), 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

  auto *title = lv_label_create(screen);
  lv_label_set_text_static(title, "DRAG THE SLIDER");
  lv_obj_set_style_text_color(title, lv_color_hex(TEXT_COLOR), 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, SCREEN_MARGIN);

  auto *hint = lv_label_create(screen);
  lv_label_set_text_static(hint, "Standard LVGL slider\nDrag the knob");
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(hint, lv_color_hex(TEXT_COLOR), 0);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -SCREEN_MARGIN);

  this->slider_ = lv_slider_create(screen);
  lv_obj_set_size(this->slider_, SLIDER_WIDTH, SLIDER_HEIGHT);
  lv_obj_center(this->slider_);
  lv_slider_set_range(this->slider_, SLIDER_MINIMUM, SLIDER_MAXIMUM);
  lv_slider_set_value(this->slider_, SLIDER_INITIAL_VALUE, LV_ANIM_OFF);
  lv_obj_set_style_bg_color(this->slider_, lv_color_hex(TRACK_COLOR), LV_PART_MAIN);
  lv_obj_set_style_bg_color(this->slider_, lv_color_hex(SLIDER_COLOR), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(this->slider_, lv_color_hex(SLIDER_COLOR), LV_PART_KNOB);
  lv_obj_set_style_pad_all(this->slider_, KNOB_PADDING, LV_PART_KNOB);
  lv_obj_add_event_cb(
      this->slider_,
      [](lv_event_t *event) {
        auto *runtime = static_cast<UiRuntime *>(lv_event_get_user_data(event));
        runtime->update_slider_value_();
      },
      LV_EVENT_VALUE_CHANGED, this);

  this->value_label_ = lv_label_create(screen);
  lv_obj_set_style_text_color(this->value_label_, lv_color_hex(TEXT_COLOR), 0);
  this->update_slider_value_();
}

void UiRuntime::start_animation_() {
  auto *marker = lv_obj_create(this->lvgl_->get_screen_active());
  lv_obj_set_size(marker, ANIMATION_SIZE, ANIMATION_SIZE);
  lv_obj_set_y(marker, ANIMATION_Y);
  lv_obj_set_style_radius(marker, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(marker, lv_color_hex(SLIDER_COLOR), 0);
  lv_obj_set_style_border_width(marker, 0, 0);
  lv_obj_set_clickable(marker, false);
  lv_obj_set_scrollable(marker, false);

  lv_anim_t animation;
  lv_anim_init(&animation);
  lv_anim_set_var(&animation, marker);
  lv_anim_set_exec_cb(&animation, [](void *object, int32_t x) {
    lv_obj_set_x(static_cast<lv_obj_t *>(object), x);
  });
  lv_anim_set_values(&animation, SCREEN_MARGIN, this->display_->get_width() - SCREEN_MARGIN - ANIMATION_SIZE);
  lv_anim_set_duration(&animation, ANIMATION_DURATION_MS);
  lv_anim_set_reverse_duration(&animation, ANIMATION_DURATION_MS);
  lv_anim_set_repeat_count(&animation, LV_ANIM_REPEAT_INFINITE);
  lv_anim_start(&animation);

  ESP_LOGI(TAG, "Continuous animation started; LVGL system monitor shows FPS");
}

void UiRuntime::update_slider_value_() {
  const int value = lv_slider_get_value(this->slider_);
  snprintf(this->value_text_, sizeof(this->value_text_), "%d", value);
  lv_label_set_text_static(this->value_label_, this->value_text_);
  lv_obj_align(this->value_label_, LV_ALIGN_CENTER, 0, VALUE_LABEL_OFFSET);

  ESP_LOGD(TAG, "Slider value: %d", value);
}

void UiRuntime::log_memory_(const char *phase) const {
  ESP_LOGI(TAG, "Memory checkpoint: %s; rendered frames=%u", phase, static_cast<unsigned>(this->rendered_frames_));

#ifdef USE_ESP32
  constexpr uint32_t INTERNAL_CAPS = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  constexpr uint32_t PSRAM_CAPS = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

  ESP_LOGI(TAG, "  Internal RAM: free=%zu, minimum=%zu, largest=%zu, total=%zu",
           heap_caps_get_free_size(INTERNAL_CAPS), heap_caps_get_minimum_free_size(INTERNAL_CAPS),
           heap_caps_get_largest_free_block(INTERNAL_CAPS), heap_caps_get_total_size(INTERNAL_CAPS));
  ESP_LOGI(TAG, "  PSRAM: free=%zu, minimum=%zu, largest=%zu, total=%zu", heap_caps_get_free_size(PSRAM_CAPS),
           heap_caps_get_minimum_free_size(PSRAM_CAPS), heap_caps_get_largest_free_block(PSRAM_CAPS),
           heap_caps_get_total_size(PSRAM_CAPS));
#endif
}

void UiRuntime::touch(touchscreen::TouchPoint point) {
  App.set_component_execution_allowlist(this->allowed_components_);

  ESP_LOGI(TAG, "Touch takeover started at (%u, %u); other component work is paused", point.x, point.y);
}

void UiRuntime::release() {
  App.set_component_execution_allowlist({});

  ESP_LOGI(TAG, "Touch takeover ended; normal component dispatch restored");
}

void UiRuntime::dump_config() {
  ESP_LOGCONFIG(TAG, "UI Runtime (LVGL memory/touch experiment):");
  ESP_LOGCONFIG(TAG, "  Display: %dx%d", this->display_->get_width(), this->display_->get_height());
  ESP_LOGCONFIG(TAG, "  Touchscreen shares display: %s", YESNO(this->touchscreen_->get_display() == this->display_));
}

}  // namespace esphome::ui_runtime
