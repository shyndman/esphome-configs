import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    DEVICE_CLASS_SWITCH,
    ENTITY_CATEGORY_CONFIG,
)
from esphome.types import ConfigType

from . import CONF_UAC_MIC_ID, UacMic

DEPENDENCIES = ["uac_mic"]

CONF_MUTE = "mute"
ICON_MICROPHONE_OFF = "mdi:microphone-off"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_ID): cv.declare_id(cg.EntityBase),
        cv.GenerateID(CONF_UAC_MIC_ID): cv.use_id(UacMic),
        cv.Optional(CONF_MUTE): switch.switch_schema(
            switch.ApplySwitch,
            device_class=DEVICE_CLASS_SWITCH,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon=ICON_MICROPHONE_OFF,
        ),
    }
)


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_UAC_MIC_ID])
    switches = switch.sub_switches(config, parent=hub)
    await switches(
        CONF_MUTE,
        hub.set_mute_switch,
        apply="set_muted(state)",
        publish="after",
    )
