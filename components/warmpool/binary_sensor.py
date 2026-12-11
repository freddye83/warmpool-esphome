import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv

from . import CONF_REGISTER, CONF_WARMPOOL_ID, REGISTER_SCHEMA, Warmpool

DEPENDENCIES = ["warmpool"]
CONF_BITMASK = "bitmask"

CONFIG_SCHEMA = binary_sensor.binary_sensor_schema().extend(
    {
        cv.GenerateID(CONF_WARMPOOL_ID): cv.use_id(Warmpool),
        cv.Required(CONF_REGISTER): REGISTER_SCHEMA,
        cv.Optional(CONF_BITMASK, default=0xFFFF): cv.hex_uint16_t,
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_WARMPOOL_ID])
    sens = await binary_sensor.new_binary_sensor(config)
    cg.add(parent.add_binary_sensor(sens, config[CONF_REGISTER], config[CONF_BITMASK]))
