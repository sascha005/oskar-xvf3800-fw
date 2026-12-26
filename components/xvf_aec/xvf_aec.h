#pragma once

#include <cmath>

#include "esphome/core/component.h"
#include "esphome/core/log.h"
#include "esphome/components/i2c/i2c.h"
#include "esphome/components/sensor/sensor.h"

namespace esphome {
namespace xvf_aec {

// XMOS XVF3800 resIDs and command IDs (see reSpeaker xvf_host.py / XMOS user guide).
static const uint8_t PP_SERVICER_RESID = 17;
static const uint8_t PP_ECHOONOFF_CMD = 23;      // echo suppression, int32 0/1
static const uint8_t PP_NLATTENONOFF_CMD = 27;   // non-linear echo attenuation, int32 0/1

static const uint8_t AEC_SERVICER_RESID = 33;
static const uint8_t AEC_CONVERGED_CMD = 3;      // int32 0/1 (ro)
static const uint8_t AEC_FAR_EXTGAIN_CMD = 5;    // float dB on the far-end reference
static const uint8_t AEC_RT60_CMD = 9;           // float s (ro)

static const uint8_t AUDIO_MGR_SERVICER_RESID = 35;
static const uint8_t AUDIO_MGR_MIC_GAIN_CMD = 0;     // float, pre-SHF microphone gain
static const uint8_t AUDIO_MGR_SYS_DELAY_CMD = 26;   // int32, reference delay in samples

static const uint8_t CTRL_DONE = 0;
static const uint8_t CTRL_WAIT = 1;
static const uint8_t SERVICER_COMMAND_RETRY = 64;

class XvfAec : public Component, public i2c::I2CDevice {
 public:
  void setup() override;
  void dump_config() override;
  void loop() override;
  float get_setup_priority() const override { return setup_priority::HARDWARE - 2; }

  // Tunable from Home Assistant (template numbers).
  void set_far_extgain(float gain);
  void set_mic_gain(float gain);

  void set_aec_converged_sensor(sensor::Sensor *s) { this->aec_converged_sensor_ = s; }
  void set_rt60_sensor(sensor::Sensor *s) { this->rt60_sensor_ = s; }

  bool write_i32(uint8_t resid, uint8_t cmd, int32_t value);
  bool write_f32(uint8_t resid, uint8_t cmd, float value);
  bool read_i32(uint8_t resid, uint8_t cmd, int32_t *out);
  bool read_f32(uint8_t resid, uint8_t cmd, float *out);

 protected:
  void apply_profile_();
  void poll_state_();

  bool profile_applied_{false};
  bool have_converged_{false};
  bool have_rt60_{false};
  uint32_t last_poll_ms_{0};
  uint32_t last_warn_ms_{0};
  uint8_t last_status_{0};
  float pending_far_extgain_{NAN};
  float pending_mic_gain_{NAN};
  sensor::Sensor *aec_converged_sensor_{nullptr};
  sensor::Sensor *rt60_sensor_{nullptr};
};

}  // namespace xvf_aec
}  // namespace esphome
