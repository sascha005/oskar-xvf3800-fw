import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import esp32, microphone, speaker
from esphome.const import CONF_ID, CONF_URL

CODEOWNERS = ["@sascha005"]
DEPENDENCIES = ["network", "microphone", "speaker"]

CONF_MICROPHONE = "microphone"
CONF_SPEAKER = "speaker"

xvf3800_ws_ns = cg.esphome_ns.namespace("xvf3800_ws")
Xvf3800Ws = xvf3800_ws_ns.class_("Xvf3800Ws", cg.Component)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Xvf3800Ws),
            cv.Required(CONF_URL): cv.string_strict,
            cv.Required(CONF_MICROPHONE): microphone.microphone_source_schema(
                min_bits_per_sample=16,
                max_bits_per_sample=16,
                min_channels=1,
                max_channels=1,
            ),
            cv.Required(CONF_SPEAKER): cv.use_id(speaker.Speaker),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
    cv.only_with_framework("esp-idf"),
)


async def to_code(config):
    # esp-idf managed component providing esp_websocket_client
    esp32.add_idf_component(name="espressif/esp_websocket_client", ref="1.7.0")

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cg.add(var.set_url(config[CONF_URL]))

    mic_source = await microphone.microphone_source_to_code(
        config[CONF_MICROPHONE], passive=False
    )
    cg.add(var.set_microphone_source(mic_source))

    spk = await cg.get_variable(config[CONF_SPEAKER])
    cg.add(var.set_speaker(spk))
