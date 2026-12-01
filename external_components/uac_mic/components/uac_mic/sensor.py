import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_MEASUREMENT_DURATION,
    STATE_CLASS_MEASUREMENT,
)
from esphome.types import ConfigType

from . import CONF_UAC_MIC_ID, UacMic

DEPENDENCIES = ["uac_mic"]

CONF_PEAK = "peak"
CONF_RMS = "rms"

UNIT_DBFS = "dBFS"
ICON_WAVEFORM = "mdi:waveform"
DEFAULT_MEASUREMENT_DURATION = "1000ms"
MIN_MEASUREMENT_DURATION_MS = 50
MAX_MEASUREMENT_DURATION_MS = 60000


def _level_sensor_schema() -> cv.Schema:
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_DBFS,
        accuracy_decimals=1,
        state_class=STATE_CLASS_MEASUREMENT,
        icon=ICON_WAVEFORM,
    )


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_ID): cv.declare_id(cg.EntityBase),
        cv.GenerateID(CONF_UAC_MIC_ID): cv.use_id(UacMic),
        cv.Optional(
            CONF_MEASUREMENT_DURATION, default=DEFAULT_MEASUREMENT_DURATION
        ): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(
                min=cv.TimePeriod(milliseconds=MIN_MEASUREMENT_DURATION_MS),
                max=cv.TimePeriod(milliseconds=MAX_MEASUREMENT_DURATION_MS),
            ),
        ),
        cv.Optional(CONF_RMS): _level_sensor_schema(),
        cv.Optional(CONF_PEAK): _level_sensor_schema(),
    }
)


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_UAC_MIC_ID])
    cg.add(
        hub.set_level_measurement_duration_ms(
            int(config[CONF_MEASUREMENT_DURATION].total_milliseconds)
        )
    )
    sensors = sensor.sub_sensors(config)
    await sensors(CONF_RMS, hub.set_audio_rms_sensor)
    await sensors(CONF_PEAK, hub.set_audio_peak_sensor)
