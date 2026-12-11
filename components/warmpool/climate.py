import esphome.codegen as cg
from esphome.components import climate
import esphome.config_validation as cv

from . import CONF_WARMPOOL_ID, Warmpool, warmpool_ns

DEPENDENCIES = ["warmpool"]
CONF_MIN_TEMPERATURE = "min_temperature"
CONF_MAX_TEMPERATURE = "max_temperature"
CONF_TEMPERATURE_STEP = "temperature_step"

WarmpoolClimate = warmpool_ns.class_("WarmpoolClimate", climate.Climate, cg.Parented.template(Warmpool))

CONFIG_SCHEMA = climate.climate_schema(WarmpoolClimate, icon="mdi:pool-thermometer").extend(
    {
        cv.GenerateID(CONF_WARMPOOL_ID): cv.use_id(Warmpool),
        cv.Optional(CONF_MIN_TEMPERATURE, default=15.0): cv.float_,
        cv.Optional(CONF_MAX_TEMPERATURE, default=40.0): cv.float_,
        cv.Optional(CONF_TEMPERATURE_STEP, default=0.5): cv.float_,
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_WARMPOOL_ID])
    var = await climate.new_climate(config)
    await cg.register_parented(var, parent)
    cg.add(var.set_temperature_range(config[CONF_MIN_TEMPERATURE], config[CONF_MAX_TEMPERATURE],
                                     config[CONF_TEMPERATURE_STEP]))
    cg.add(parent.set_climate(var))
