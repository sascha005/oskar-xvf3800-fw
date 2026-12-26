import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import i2c, sensor
from esphome.const import CONF_ID, ENTITY_CATEGORY_DIAGNOSTIC

CODEOWNERS = ["@sascha005"]
DEPENDENCIES = ["i2c"]
AUTO_LOAD = ["sensor"]

CONF_AEC_CONVERGED = "aec_converged"
CONF_RT60 = "rt60"

xvf_aec_ns = cg.esphome_ns.namespace("xvf_aec")
XvfAec = xvf_aec_ns.class_("XvfAec", cg.Component, i2c.I2CDevice)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(XvfAec),
            cv.Optional(CONF_AEC_CONVERGED): sensor.sensor_schema(
                accuracy_decimals=0,
                icon="mdi:check-decagram",
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_RT60): sensor.sensor_schema(
                accuracy_decimals=2,
                unit_of_measurement="s",
                icon="mdi:waveform",
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(i2c.i2c_device_schema(0x2C))
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await i2c.register_i2c_device(var, config)

    if CONF_AEC_CONVERGED in config:
        sens = await sensor.new_sensor(config[CONF_AEC_CONVERGED])
        cg.add(var.set_aec_converged_sensor(sens))

    if CONF_RT60 in config:
        sens = await sensor.new_sensor(config[CONF_RT60])
        cg.add(var.set_rt60_sensor(sens))
