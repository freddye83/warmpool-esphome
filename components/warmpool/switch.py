import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv

from . import CONF_REGISTER, CONF_WARMPOOL_ID, Warmpool, warmpool_ns

DEPENDENCIES = ["warmpool"]
CONF_ON_VALUE = "on_value"
CONF_OFF_VALUE = "off_value"

WarmpoolSwitch = warmpool_ns.class_("WarmpoolSwitch", switch.Switch, cg.Parented.template(Warmpool))

# Seuls les blocs de réglages (1011-1090 et 1091-1180) sont inscriptibles.
CONFIG_SCHEMA = switch.switch_schema(WarmpoolSwitch, block_inverted=True, default_restore_mode="DISABLED").extend(
    {
        cv.GenerateID(CONF_WARMPOOL_ID): cv.use_id(Warmpool),
        cv.Required(CONF_REGISTER): cv.int_range(min=1011, max=1180),
        cv.Optional(CONF_ON_VALUE, default=1): cv.uint16_t,
        cv.Optional(CONF_OFF_VALUE, default=0): cv.uint16_t,
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_WARMPOOL_ID])
    sw = await switch.new_switch(config)
    await cg.register_parented(sw, parent)
    cg.add(sw.set_register(config[CONF_REGISTER]))
    cg.add(sw.set_values(config[CONF_ON_VALUE], config[CONF_OFF_VALUE]))
    cg.add(parent.add_switch(sw))
