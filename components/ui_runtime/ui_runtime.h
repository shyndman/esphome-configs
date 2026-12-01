#pragma once

#include <array>

#include "esphome/core/component.h"
#include "esphome/components/display/display.h"
#include "esphome/components/lvgl/lvgl_esphome.h"
#include "esphome/components/touchscreen/touchscreen.h"

namespace esphome::ui_runtime {

class UiRuntime final : public Component, public touchscreen::TouchListener {
 public:
  UiRuntime(display::Display *display, touchscreen::Touchscreen *touchscreen, lvgl::LvglComponent *lvgl)
      : display_(display), touchscreen_(touchscreen), lvgl_(lvgl), allowed_components_{this, display, touchscreen, lvgl} {}

  void setup() override;
  float get_setup_priority() const override { return setup_priority::LATE; }
  void touch(touchscreen::TouchPoint point) override;
  void release() override;
  void dump_config() override;

 protected:
  void create_demo_();
  void start_animation_();
  void update_slider_value_();
  void log_memory_(const char *phase) const;

  display::Display *const display_;
  touchscreen::Touchscreen *const touchscreen_;
  lvgl::LvglComponent *const lvgl_;
  const std::array<const Component *, 4> allowed_components_;
  lv_obj_t *slider_{nullptr};
  lv_obj_t *value_label_{nullptr};
  char value_text_[sizeof("100")]{};
  uint32_t rendered_frames_{0};
};

}  // namespace esphome::ui_runtime
