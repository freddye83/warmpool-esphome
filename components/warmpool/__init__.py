import esphome.codegen as cg
from esphome import pins
from esphome.components import uart
import esphome.config_validation as cv
from esphome.const import CONF_FLOW_CONTROL_PIN, CONF_ID

CODEOWNERS = ["@freddye83"]
DEPENDENCIES = ["uart"]
MULTI_CONF = False

CONF_WARMPOOL_ID = "warmpool_id"
CONF_SEND_WRITES = "send_writes"
CONF_ACK_WRITES = "ack_writes"
CONF_RESPONSE_DELAY = "response_delay"
CONF_FRAME_TIMEOUT = "frame_timeout"
CONF_MAX_SNAPSHOT_AGE = "max_snapshot_age"
CONF_SETTINGS_FLAG = "settings_flag"
CONF_EXTRA_FLAG = "extra_flag"
CONF_WRITE_MODE_SETPOINTS = "write_mode_setpoints"
CONF_REGISTER = "register"

warmpool_ns = cg.esphome_ns.namespace("warmpool")
Warmpool = warmpool_ns.class_("Warmpool", cg.Component, uart.UARTDevice)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Warmpool),
            cv.Optional(CONF_FLOW_CONTROL_PIN): pins.gpio_output_pin_schema,
            # Par défaut le composant ne fait qu'écouter : rien n'est émis sur le bus.
            cv.Optional(CONF_SEND_WRITES, default=False): cv.boolean,
            cv.Optional(CONF_ACK_WRITES, default=True): cv.boolean,
            cv.Optional(CONF_RESPONSE_DELAY, default="5ms"): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_FRAME_TIMEOUT, default="15ms"): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_MAX_SNAPSHOT_AGE, default="60s"): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_SETTINGS_FLAG, default=0x0001): cv.hex_uint16_t,
            cv.Optional(CONF_EXTRA_FLAG, default=0x0010): cv.hex_uint16_t,
            cv.Optional(CONF_WRITE_MODE_SETPOINTS, default=True): cv.boolean,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "warmpool", baud_rate=9600, require_rx=True, require_tx=True, parity="NONE", stop_bits=1, data_bits=8
)

REGISTER_SCHEMA = cv.int_range(min=1001, max=3090)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    if CONF_FLOW_CONTROL_PIN in config:
        pin = await cg.gpio_pin_expression(config[CONF_FLOW_CONTROL_PIN])
        cg.add(var.set_flow_control_pin(pin))
    cg.add(var.set_send_writes(config[CONF_SEND_WRITES]))
    cg.add(var.set_ack_writes(config[CONF_ACK_WRITES]))
    cg.add(var.set_response_delay(config[CONF_RESPONSE_DELAY].total_milliseconds))
    cg.add(var.set_frame_timeout(config[CONF_FRAME_TIMEOUT].total_milliseconds))
    cg.add(var.set_max_snapshot_age(config[CONF_MAX_SNAPSHOT_AGE].total_milliseconds))
    cg.add(var.set_settings_flag(config[CONF_SETTINGS_FLAG]))
    cg.add(var.set_extra_flag(config[CONF_EXTRA_FLAG]))
    cg.add(var.set_write_mode_setpoints(config[CONF_WRITE_MODE_SETPOINTS]))
