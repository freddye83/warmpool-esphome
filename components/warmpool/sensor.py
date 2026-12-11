import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import CONF_MULTIPLY

from . import CONF_REGISTER, CONF_WARMPOOL_ID, REGISTER_SCHEMA, Warmpool

DEPENDENCIES = ["warmpool"]
CONF_SIGNED = "signed"

CONFIG_SCHEMA = sensor.sensor_schema().extend(
    {
        cv.GenerateID(CONF_WARMPOOL_ID): cv.use_id(Warmpool),
        cv.Required(CONF_REGISTER): REGISTER_SCHEMA,
        cv.Optional(CONF_MULTIPLY, default=1.0): cv.float_,
        cv.Optional(CONF_SIGNED, default=True): cv.boolean,
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_WARMPOOL_ID])
    sens = await sensor.new_sensor(config)
    cg.add(parent.add_sensor(sens, config[CONF_REGISTER], config[CONF_MULTIPLY], config[CONF_SIGNED]))
