import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    ENTITY_CATEGORY_CONFIG,
    UNIT_DECIBEL,
)
from esphome.types import ConfigType

from . import CONF_UAC_MIC_ID, UacMic

DEPENDENCIES = ["uac_mic"]

CONF_GAIN = "gain"
ICON_VOLUME_HIGH = "mdi:volume-high"
MIN_GAIN_DB = -24.0
MAX_GAIN_DB = 36.0
GAIN_STEP_DB = 1.0

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_ID): cv.declare_id(cg.EntityBase),
        cv.GenerateID(CONF_UAC_MIC_ID): cv.use_id(UacMic),
        cv.Optional(CONF_GAIN): number.number_schema(
            number.ApplyNumber,
            unit_of_measurement=UNIT_DECIBEL,
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon=ICON_VOLUME_HIGH,
        ),
    }
)


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_UAC_MIC_ID])
    numbers = number.sub_numbers(config, parent=hub)
    await numbers(
        CONF_GAIN,
        hub.set_gain_number,
        min_value=MIN_GAIN_DB,
        max_value=MAX_GAIN_DB,
        step=GAIN_STEP_DB,
        apply="set_gain_db(value)",
        publish="after",
    )
