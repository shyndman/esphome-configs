import struct

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import pins
from esphome.components import switch
from esphome.core import CORE, HexInt

from . import am_tx_ns

AmTxSwitch = am_tx_ns.class_("AmTxSwitch", switch.Switch, cg.Component)

CONF_DOUT_PIN = "dout_pin"
CONF_CLK_PIN = "clk_pin"
CONF_AUDIO_FILE = "audio_file"
CONF_SAMPLE_RATE = "sample_rate"
CONF_LOOP = "loop"
CONF_RAW_DATA_ID = "raw_data_id"

CONFIG_SCHEMA = (
    switch.switch_schema(AmTxSwitch)
    .extend(
        {
            cv.Required(CONF_DOUT_PIN): pins.internal_gpio_output_pin_number,
            cv.Required(CONF_CLK_PIN): pins.internal_gpio_output_pin_number,
            cv.Required(CONF_AUDIO_FILE): cv.string,
            cv.Optional(CONF_SAMPLE_RATE, default=16000): cv.int_range(
                min=8000, max=48000
            ),
            cv.Optional(CONF_LOOP, default=True): cv.boolean,
            cv.GenerateID(CONF_RAW_DATA_ID): cv.declare_id(cg.uint8),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


def _parse_wav(path, expected_rate):
    with open(path, "rb") as f:
        riff = f.read(12)
    if len(riff) < 12 or riff[0:4] != b"RIFF" or riff[8:12] != b"WAVE":
        raise cv.Invalid(f"{path} is not a RIFF/WAVE file")

    with open(path, "rb") as f:
        f.seek(12)
        fmt = None
        data = None
        while True:
            header = f.read(8)
            if len(header) < 8:
                break
            chunk_id, chunk_size = struct.unpack("<4sI", header)
            payload = f.read(chunk_size)
            if chunk_id == b"fmt ":
                fmt = payload
            elif chunk_id == b"data":
                data = payload
            # chunks are word-aligned
            if chunk_size % 2 == 1:
                f.read(1)

    if fmt is None or len(fmt) < 16:
        raise cv.Invalid(f"{path} missing fmt chunk")
    audio_format, num_channels, sample_rate, _, _, bits_per_sample = struct.unpack(
        "<HHIIHH", fmt[:16]
    )
    if audio_format != 1:
        raise cv.Invalid(
            f"{path} must be uncompressed PCM (audio_format=1), got {audio_format}"
        )
    if num_channels != 1:
        raise cv.Invalid(f"{path} must be mono, got {num_channels} channels")
    if bits_per_sample != 16:
        raise cv.Invalid(
            f"{path} must be 16-bit, got {bits_per_sample} bits per sample"
        )
    if sample_rate != expected_rate:
        raise cv.Invalid(
            f"{path} sample rate {sample_rate} != configured sample_rate {expected_rate}"
        )
    if data is None:
        raise cv.Invalid(f"{path} missing data chunk")
    return data


async def to_code(config):
    path = CORE.relative_config_path(config[CONF_AUDIO_FILE])
    data = _parse_wav(path, config[CONF_SAMPLE_RATE])

    rhs = [HexInt(b) for b in data]
    prog = cg.progmem_array(config[CONF_RAW_DATA_ID], rhs)

    var = await switch.new_switch(config)
    await cg.register_component(var, config)
    cg.add(var.set_dout_pin(config[CONF_DOUT_PIN]))
    cg.add(var.set_clk_pin(config[CONF_CLK_PIN]))
    cg.add(var.set_sample_rate(config[CONF_SAMPLE_RATE]))
    cg.add(var.set_loop(config[CONF_LOOP]))
    cg.add(var.set_pcm_data(prog, len(data)))
