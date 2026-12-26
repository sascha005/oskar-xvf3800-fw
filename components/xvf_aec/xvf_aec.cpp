#include "xvf_aec.h"

#include <cmath>
#include <cstring>

#include "esphome/core/hal.h"

namespace esphome {
namespace xvf_aec {

static const char *const TAG = "xvf_aec";

void XvfAec::setup() {
  ESP_LOGCONFIG(TAG, "Setting up XVF3800 AEC tuning...");
  // The reseaker component resets the DSP and waits 3 s before it applies its own
  // audio tuning. Give it time, then pin the echo-cancellation settings and log
  // the current state.
  this->set_timeout(8000, [this]() { this->apply_profile_(); });
}

void XvfAec::dump_config() {
  ESP_LOGCONFIG(TAG, "XVF3800 AEC tuning:");
  LOG_I2C_DEVICE(this);
  ESP_LOGCONFIG(TAG, "  profile applied: %s", this->profile_applied_ ? "yes" : "no");
}

void XvfAec::loop() {
  if (!this->profile_applied_ || this->last_poll_ms_ == 0) {
    return;
  }
  // Until both diagnostics have been read once, poll quickly (the servicer is
  // often busy right after boot), then back off to 30 s.
  const uint32_t interval = (this->have_converged_ && this->have_rt60_) ? 30000 : 5000;
  if (millis() - this->last_poll_ms_ < interval) {
    return;
  }
  this->last_poll_ms_ = millis();
  this->poll_state_();
}

bool XvfAec::write_i32(uint8_t resid, uint8_t cmd, int32_t value) {
  uint8_t payload[7] = {resid, cmd, 4};
  memcpy(&payload[3], &value, sizeof(value));
  i2c::ErrorCode err = this->write(payload, sizeof(payload));
  if (err != i2c::ERROR_OK) {
    ESP_LOGW(TAG, "write %u/%u failed: %d", resid, cmd, (int) err);
    return false;
  }
  return true;
}

bool XvfAec::write_f32(uint8_t resid, uint8_t cmd, float value) {
  uint8_t payload[7] = {resid, cmd, 4};
  memcpy(&payload[3], &value, sizeof(value));
  i2c::ErrorCode err = this->write(payload, sizeof(payload));
  if (err != i2c::ERROR_OK) {
    ESP_LOGW(TAG, "write %u/%u failed: %d", resid, cmd, (int) err);
    return false;
  }
  return true;
}

bool XvfAec::read_i32(uint8_t resid, uint8_t cmd, int32_t *out) {
  uint8_t req[3] = {resid, (uint8_t) (cmd | 0x80), 5};  // 4 bytes + status
  uint8_t resp[5];
  i2c::ErrorCode err = this->write_read(req, sizeof(req), resp, sizeof(resp));
  if (err != i2c::ERROR_OK) {
    ESP_LOGV(TAG, "read %u/%u failed: %d", resid, cmd, (int) err);
    return false;
  }
  this->last_status_ = resp[0];
  if (resp[0] != CTRL_DONE) {
    ESP_LOGV(TAG, "read %u/%u status 0x%02X", resid, cmd, resp[0]);
    return false;
  }
  memcpy(out, &resp[1], sizeof(*out));
  return true;
}

bool XvfAec::read_f32(uint8_t resid, uint8_t cmd, float *out) {
  uint8_t req[3] = {resid, (uint8_t) (cmd | 0x80), 5};
  uint8_t resp[5];
  i2c::ErrorCode err = this->write_read(req, sizeof(req), resp, sizeof(resp));
  if (err != i2c::ERROR_OK) {
    ESP_LOGV(TAG, "read %u/%u failed: %d", resid, cmd, (int) err);
    return false;
  }
  this->last_status_ = resp[0];
  if (resp[0] != CTRL_DONE) {
    ESP_LOGV(TAG, "read %u/%u status 0x%02X", resid, cmd, resp[0]);
    return false;
  }
  memcpy(out, &resp[1], sizeof(*out));
  return true;
}

void XvfAec::apply_profile_() {
  // Echo suppression + non-linear echo attenuation on. Both default to on in the
  // XMOS firmware, but older images/configs may have them off; make it explicit.
  this->write_i32(PP_SERVICER_RESID, PP_ECHOONOFF_CMD, 1);
  this->write_i32(PP_SERVICER_RESID, PP_NLATTENONOFF_CMD, 1);

  if (!std::isnan(this->pending_far_extgain_)) {
    this->write_f32(AEC_SERVICER_RESID, AEC_FAR_EXTGAIN_CMD, this->pending_far_extgain_);
  }
  if (!std::isnan(this->pending_mic_gain_)) {
    this->write_f32(AUDIO_MGR_SERVICER_RESID, AUDIO_MGR_MIC_GAIN_CMD, this->pending_mic_gain_);
  }

  this->profile_applied_ = true;
  this->last_poll_ms_ = millis();

  int32_t v = 0;
  float f = 0.0f;
  if (this->read_i32(AEC_SERVICER_RESID, AEC_CONVERGED_CMD, &v)) {
    ESP_LOGI(TAG, "AEC converged: %s", v ? "yes" : "no");
  }
  if (this->read_f32(AEC_SERVICER_RESID, AEC_RT60_CMD, &f)) {
    ESP_LOGI(TAG, "AEC RT60: %.3f s", f);
  }
  if (this->read_f32(AEC_SERVICER_RESID, AEC_FAR_EXTGAIN_CMD, &f)) {
    ESP_LOGI(TAG, "AEC far-end gain: %.2f dB", f);
  }
  if (this->read_f32(AUDIO_MGR_SERVICER_RESID, AUDIO_MGR_MIC_GAIN_CMD, &f)) {
    ESP_LOGI(TAG, "Mic gain (pre SHF): %.2f", f);
  }
  if (this->read_i32(AUDIO_MGR_SERVICER_RESID, AUDIO_MGR_SYS_DELAY_CMD, &v)) {
    ESP_LOGI(TAG, "System delay: %d samples", (int) v);
  }
  if (this->read_i32(PP_SERVICER_RESID, PP_ECHOONOFF_CMD, &v)) {
    ESP_LOGI(TAG, "PP_ECHOONOFF: %d", (int) v);
  }
  if (this->read_i32(PP_SERVICER_RESID, PP_NLATTENONOFF_CMD, &v)) {
    ESP_LOGI(TAG, "PP_NLATTENONOFF: %d", (int) v);
  }
}

void XvfAec::poll_state_() {
  int32_t converged = 0;
  float rt60 = 0.0f;
  bool have_converged = false;
  bool have_rt60 = false;
  for (int attempt = 0; attempt < 3 && !(have_converged && have_rt60); attempt++) {
    if (!have_converged) {
      have_converged = this->read_i32(AEC_SERVICER_RESID, AEC_CONVERGED_CMD, &converged);
    }
    if (!have_rt60) {
      have_rt60 = this->read_f32(AEC_SERVICER_RESID, AEC_RT60_CMD, &rt60);
    }
    if (!(have_converged && have_rt60)) {
      delay(50);
    }
  }
  if (!have_converged || !have_rt60) {
    if (this->last_warn_ms_ == 0 || millis() - this->last_warn_ms_ > 60000) {
      this->last_warn_ms_ = millis();
      ESP_LOGW(TAG, "AEC status read incomplete: converged=%s rt60=%s status=0x%02X",
               have_converged ? "ok" : "fail", have_rt60 ? "ok" : "fail", this->last_status_);
    }
  }

  if (have_converged) {
    this->have_converged_ = true;
    ESP_LOGD(TAG, "AEC converged: %s", converged ? "yes" : "no");
    if (this->aec_converged_sensor_ != nullptr) {
      this->aec_converged_sensor_->publish_state((float) converged);
    }
  }
  if (have_rt60) {
    this->have_rt60_ = true;
    ESP_LOGD(TAG, "AEC RT60: %.3f s", rt60);
    if (this->rt60_sensor_ != nullptr) {
      this->rt60_sensor_->publish_state(rt60);
    }
  }
}

void XvfAec::set_far_extgain(float gain) {
  this->pending_far_extgain_ = gain;
  if (this->profile_applied_) {
    this->write_f32(AEC_SERVICER_RESID, AEC_FAR_EXTGAIN_CMD, gain);
    ESP_LOGI(TAG, "AEC far-end gain set to %.2f dB", gain);
  }
}

void XvfAec::set_mic_gain(float gain) {
  this->pending_mic_gain_ = gain;
  if (this->profile_applied_) {
    this->write_f32(AUDIO_MGR_SERVICER_RESID, AUDIO_MGR_MIC_GAIN_CMD, gain);
    ESP_LOGI(TAG, "Mic gain (pre SHF) set to %.2f", gain);
  }
}

}  // namespace xvf_aec
}  // namespace esphome
