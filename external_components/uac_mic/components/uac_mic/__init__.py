from collections.abc import Callable
import logging

import esphome.codegen as cg
from esphome.components import audio, esp32, microphone
from esphome.components.esp32 import (
    VARIANT_ESP32H4,
    VARIANT_ESP32P4,
    VARIANT_ESP32S2,
    VARIANT_ESP32S3,
    VARIANT_ESP32S31,
    add_idf_component,
    add_idf_sdkconfig_option,
)
from esphome.components.logger import DOMAIN as LOGGER_DOMAIN
import esphome.config_validation as cv
from esphome.const import (
    CONF_BITS_PER_SAMPLE,
    CONF_CHANNELS,
    CONF_HARDWARE_UART,
    CONF_ID,
    CONF_MICROPHONE,
    CONF_SAMPLE_RATE,
)
from esphome.core import HexInt
import esphome.final_validate as fv
from esphome.types import ConfigType

_LOGGER = logging.getLogger(__name__)

AUTO_LOAD = ["audio", "ring_buffer"]
CODEOWNERS = ["@shyndman"]
CONFLICTS_WITH = ["usb_host", "tinyusb"]
DEPENDENCIES = ["esp32", "microphone"]
DOMAIN = "uac_mic"

USB_DEVICE_UAC_COMPONENT = "espressif/usb_device_uac"
USB_DEVICE_UAC_VERSION = "1.3.2"

CONF_BUFFER_DURATION = "buffer_duration"
CONF_INTERVAL_MS = "interval_ms"
CONF_MANUFACTURER = "manufacturer"
CONF_PRODUCT = "product"
CONF_PRODUCT_ID = "product_id"
CONF_RESOLVED_SAMPLE_RATE = "_resolved_sample_rate"
CONF_SERIAL_NUMBER = "serial_number"
CONF_UAC_MIC_ID = "uac_mic_id"
CONF_VENDOR_ID = "vendor_id"

INTERNAL_BITS_PER_SAMPLE = 32

DEFAULT_VENDOR_ID = 0x303A
DEFAULT_PRODUCT_ID = 0x8000
DEFAULT_MANUFACTURER = "Espressif"
DEFAULT_PRODUCT = "ESP UAC Microphone"
DEFAULT_SERIAL_NUMBER = "12345678"
DEFAULT_INTERVAL_MS = 10
MIN_INTERVAL_MS = 1
MAX_INTERVAL_MS = 50
DEFAULT_BUFFER_DURATION_MS = "100ms"
MIN_BUFFER_DURATION_MS = 20
MAX_BUFFER_DURATION_MS = 1000
SPEAKER_CHANNEL_DISABLED = 0

SUPPORTED_VARIANTS = [
    VARIANT_ESP32S2,
    VARIANT_ESP32S3,
    VARIANT_ESP32P4,
    VARIANT_ESP32S31,
    VARIANT_ESP32H4,
]

BIT_RESOLUTION_OPTIONS: dict[int, str] = {
    16: "CONFIG_UAC_BIT_RESOLUTION_16",
    24: "CONFIG_UAC_BIT_RESOLUTION_24_IN_24",
    32: "CONFIG_UAC_BIT_RESOLUTION_32",
}

uac_mic_ns = cg.esphome_ns.namespace("uac_mic")
UacMic = uac_mic_ns.class_("UacMic", cg.Component)


def _validate_supported_bits_per_sample(config: ConfigType) -> ConfigType:
    bits = config[CONF_BITS_PER_SAMPLE]
    if bits not in BIT_RESOLUTION_OPTIONS:
        allowed = ", ".join(str(v) for v in sorted(BIT_RESOLUTION_OPTIONS))
        raise cv.Invalid(
            f"Unsupported bits_per_sample {bits}; expected one of: {allowed}",
            path=[CONF_BITS_PER_SAMPLE],
        )
    return config


def _validate_buffer_duration(value: cv.TimePeriodMilliseconds) -> cv.TimePeriodMilliseconds:
    ms = int(value.total_milliseconds)
    if ms < MIN_BUFFER_DURATION_MS or ms > MAX_BUFFER_DURATION_MS:
        raise cv.Invalid(
            f"buffer_duration must be between {MIN_BUFFER_DURATION_MS}ms and {MAX_BUFFER_DURATION_MS}ms"
        )
    return value


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(UacMic),
            cv.Required(CONF_MICROPHONE): cv.All(
                microphone.microphone_source_schema(
                    min_bits_per_sample=16,
                    max_bits_per_sample=32,
                    min_channels=1,
                    max_channels=4,
                ),
                _validate_supported_bits_per_sample,
            ),
            cv.Optional(CONF_VENDOR_ID, default=DEFAULT_VENDOR_ID): cv.hex_uint16_t,
            cv.Optional(CONF_PRODUCT_ID, default=DEFAULT_PRODUCT_ID): cv.hex_uint16_t,
            cv.Optional(CONF_MANUFACTURER, default=DEFAULT_MANUFACTURER): cv.string,
            cv.Optional(CONF_PRODUCT, default=DEFAULT_PRODUCT): cv.string,
            cv.Optional(CONF_SERIAL_NUMBER, default=DEFAULT_SERIAL_NUMBER): cv.string,
            cv.Optional(CONF_INTERVAL_MS, default=DEFAULT_INTERVAL_MS): cv.int_range(
                min=MIN_INTERVAL_MS,
                max=MAX_INTERVAL_MS,
            ),
            cv.Optional(
                CONF_BUFFER_DURATION, default=DEFAULT_BUFFER_DURATION_MS
            ): cv.All(cv.positive_time_period_milliseconds, _validate_buffer_duration),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_with_framework("esp-idf"),
    esp32.only_on_variant(supported=SUPPORTED_VARIANTS),
)


def _capture_microphone_sample_rate(
    uac_config: ConfigType,
) -> Callable[[ConfigType], ConfigType]:
    def _validator(mic_config: ConfigType) -> ConfigType:
        sample_rate = mic_config.get(CONF_SAMPLE_RATE)
        min_rate = mic_config.get(audio.CONF_MIN_SAMPLE_RATE)
        max_rate = mic_config.get(audio.CONF_MAX_SAMPLE_RATE)

        if sample_rate is None and min_rate is not None and min_rate == max_rate:
            sample_rate = min_rate

        if sample_rate is None:
            raise cv.Invalid(
                "The referenced microphone must define a fixed sample_rate for UAC streaming"
            )

        uac_config[CONF_RESOLVED_SAMPLE_RATE] = int(sample_rate)
        return mic_config

    return _validator


def _final_validate(config: ConfigType) -> ConfigType:
    full_config = fv.full_config.get()
    logger_config = full_config.get(LOGGER_DOMAIN)

    if logger_config and logger_config.get(CONF_HARDWARE_UART) == "USB_CDC":
        raise cv.Invalid(
            "'uac_mic' cannot be used with 'logger.hardware_uart: USB_CDC' because "
            "both require the USB OTG peripheral. Set 'logger.hardware_uart: UART0'."
        )

    mic_source_config = config[CONF_MICROPHONE]
    microphone.final_validate_microphone_source_schema(DOMAIN)(mic_source_config)

    cv.Schema(
        {
            cv.Required(CONF_MICROPHONE): fv.id_declaration_match_schema(
                _capture_microphone_sample_rate(config)
            ),
        },
        extra=cv.ALLOW_EXTRA,
    )(mic_source_config)

    return config


FINAL_VALIDATE_SCHEMA = _final_validate


def _configure_uac_sdkconfig(
    config: ConfigType,
    sample_rate: int,
    bits_per_sample: int,
    num_channels: int,
) -> None:
    add_idf_component(name=USB_DEVICE_UAC_COMPONENT, ref=USB_DEVICE_UAC_VERSION)

    add_idf_sdkconfig_option("CONFIG_UAC_SPEAKER_CHANNEL_NUM", SPEAKER_CHANNEL_DISABLED)
    add_idf_sdkconfig_option("CONFIG_UAC_MIC_CHANNEL_NUM", num_channels)
    add_idf_sdkconfig_option("CONFIG_UAC_SAMPLE_RATE", sample_rate)
    add_idf_sdkconfig_option("CONFIG_UAC_MIC_INTERVAL_MS", config[CONF_INTERVAL_MS])

    for bits, option_name in BIT_RESOLUTION_OPTIONS.items():
        add_idf_sdkconfig_option(option_name, bits == bits_per_sample)
    add_idf_sdkconfig_option("CONFIG_UAC_BIT_RESOLUTION_24_IN_32", False)

    add_idf_sdkconfig_option("CONFIG_UAC_TUSB_VID", HexInt(config[CONF_VENDOR_ID]))
    add_idf_sdkconfig_option("CONFIG_UAC_TUSB_PID", HexInt(config[CONF_PRODUCT_ID]))
    add_idf_sdkconfig_option("CONFIG_UAC_TUSB_MANUFACTURER", config[CONF_MANUFACTURER])
    add_idf_sdkconfig_option("CONFIG_UAC_TUSB_PRODUCT", config[CONF_PRODUCT])
    add_idf_sdkconfig_option("CONFIG_UAC_TUSB_SERIAL_NUM", config[CONF_SERIAL_NUMBER])


async def to_code(config: ConfigType) -> None:
    mic_source_config = config[CONF_MICROPHONE]
    sample_rate = int(config[CONF_RESOLVED_SAMPLE_RATE])
    num_channels = len(mic_source_config[CONF_CHANNELS])
    bits_per_sample = int(mic_source_config[CONF_BITS_PER_SAMPLE])
    buffer_duration_ms = int(config[CONF_BUFFER_DURATION].total_milliseconds)

    _LOGGER.info(
        "Configuring %s (%s %s): %d Hz, %d-bit, %d ch, interval=%dms, buffer=%dms",
        DOMAIN,
        USB_DEVICE_UAC_COMPONENT,
        USB_DEVICE_UAC_VERSION,
        sample_rate,
        bits_per_sample,
        num_channels,
        config[CONF_INTERVAL_MS],
        buffer_duration_ms,
    )

    _configure_uac_sdkconfig(config, sample_rate, bits_per_sample, num_channels)

    # Request 32-bit samples from MicrophoneSource so dB gain runs at full Q31
    # precision before narrowing to the configured USB bit depth.
    internal_mic_source_config = {
        **mic_source_config,
        CONF_BITS_PER_SAMPLE: INTERNAL_BITS_PER_SAMPLE,
    }
    mic_source = await microphone.microphone_source_to_code(
        internal_mic_source_config,
        passive=False,
    )

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cg.add(var.set_microphone_source(mic_source))
    cg.add(var.set_output_bits_per_sample(bits_per_sample))
    cg.add(var.set_buffer_duration_ms(buffer_duration_ms))
    cg.add(
        var.set_usb_identity(
            config[CONF_VENDOR_ID],
            config[CONF_PRODUCT_ID],
            config[CONF_MANUFACTURER],
            config[CONF_PRODUCT],
            config[CONF_SERIAL_NUMBER],
        )
    )
