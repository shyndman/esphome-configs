"""Headunit native-slider experiment; requires the local ESPHome execution-filter patch."""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components.lvgl.defines import add_lv_use
from esphome.const import CONF_ID
from esphome.core import ID, CoroPriority, coroutine_with_priority
from esphome.types import ConfigType

DEPENDENCIES = ["display", "touchscreen", "lvgl"]

ui_runtime_ns = cg.esphome_ns.namespace("ui_runtime")
UiRuntime = ui_runtime_ns.class_("UiRuntime", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(UiRuntime),
    }
).extend(cv.COMPONENT_SCHEMA)


@coroutine_with_priority(CoroPriority.CORE)
async def to_code(config: ConfigType) -> None:
    add_lv_use("slider", "bar", "label", "sysmon", "perf_monitor", "observer")

    panel = await cg.get_variable(ID("panel"))
    touch = await cg.get_variable(ID("panel_touch"))
    lvgl = await cg.get_variable(ID("headunit_lvgl"))

    var = cg.new_Pvariable(config[CONF_ID], panel, touch, lvgl)
    await cg.register_component(var, config)

    cg.add_define("USE_COMPONENT_EXECUTION_FILTER")
