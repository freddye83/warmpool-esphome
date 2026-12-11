import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_TYPE

from . import CONF_WARMPOOL_ID, Warmpool

DEPENDENCIES = ["warmpool"]

TYPES = {
    "faults": "set_faults_text_sensor",
    "bus_state": "set_bus_state_text_sensor",
}

CONFIG_SCHEMA = text_sensor.text_sensor_schema().extend(
    {
        cv.GenerateID(CONF_WARMPOOL_ID): cv.use_id(Warmpool),
        cv.Required(CONF_TYPE): cv.one_of(*TYPES, lower=True),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_WARMPOOL_ID])
    sens = await text_sensor.new_text_sensor(config)
    cg.add(getattr(parent, TYPES[config[CONF_TYPE]])(sens))
