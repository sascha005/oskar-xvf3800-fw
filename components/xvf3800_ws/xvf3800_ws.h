#pragma once

#include "esphome/core/component.h"
#include "esphome/components/audio/audio.h"
#include "esphome/components/microphone/microphone_source.h"
#include "esphome/components/speaker/speaker.h"

#include "esp_event.h"

#include <mutex>
#include <string>
#include <vector>

namespace esphome {
namespace xvf3800_ws {

class Xvf3800Ws : public Component {
 public:
  void set_url(const std::string &url) { this->url_ = url; }
  void set_microphone_source(microphone::MicrophoneSource *src) { this->mic_source_ = src; }
  void set_speaker(speaker::Speaker *spk) { this->speaker_ = spk; }

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  /// 0 = idle, 1 = listening, 2 = thinking, 3 = speaking
  int get_phase() const { return this->phase_; }
  /// 0 = auto, 1 = local, 2 = cloud
  int get_mode() const { return this->mode_; }
  /// Beam-Lock-Befehle vom Server (Sequenzzaehler + Zielzustand)
  int get_beam_seq() const { return this->beam_seq_; }
  bool get_beam_lock() const { return this->beam_lock_; }
  bool is_ws_connected() const { return this->ws_connected_; }

 protected:
  static void ws_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data);
  void on_ws_event_(int32_t event_id, void *event_data);
  void handle_text_(const std::string &text);
  void handle_binary_(const uint8_t *data, size_t len);
  void connect_();
  void on_mic_data_(const std::vector<uint8_t> &data);

  std::string url_;
  microphone::MicrophoneSource *mic_source_{nullptr};
  speaker::Speaker *speaker_{nullptr};

  void *ws_handle_{nullptr};
  bool ws_connected_{false};
  int phase_{0};
  int mode_{0};
  int beam_seq_{0};
  bool beam_lock_{false};

  uint32_t last_audio_rx_ms_{0};
  uint8_t *rx_buf_{nullptr};
  size_t rx_cap_{0};
  size_t rx_head_{0};
  size_t rx_tail_{0};
  size_t rx_fill_{0};
  std::mutex rx_mutex_;
  uint32_t last_connect_attempt_ms_{0};
  std::string text_buffer_;
  size_t text_expected_{0};
};

}  // namespace xvf3800_ws
}  // namespace esphome
