#include "xvf3800_ws.h"

#include "esphome/core/log.h"

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_websocket_client.h"

namespace esphome {
namespace xvf3800_ws {

static const char *const TAG = "xvf3800_ws";

void Xvf3800Ws::setup() {
  if (this->mic_source_ == nullptr) {
    ESP_LOGE(TAG, "No microphone source configured");
    this->mark_failed();
    return;
  }
  if (this->speaker_ != nullptr) {
    // Downlink from the server is mono 24 kHz s16le.
    this->speaker_->set_audio_stream_info(audio::AudioStreamInfo(16, 1, 24000));
  }
  this->mic_source_->add_data_callback(
      [this](const std::vector<uint8_t> &data) { this->on_mic_data_(data); });
  this->mic_source_->start();
  this->connect_();
}

void Xvf3800Ws::loop() {
  if (this->speaker_ == nullptr) {
    return;
  }
  bool should_stop = false;
  {
    std::lock_guard<std::mutex> lock(this->rx_mutex_);
    if (this->rx_offset_ < this->rx_buffer_.size()) {
      // TTS-Audio kommt schneller als Echtzeit -> nur so viel schreiben, wie der Speaker annimmt.
      if (!this->speaker_->is_running()) {
        this->speaker_->start();
      }
      size_t n = this->speaker_->play(this->rx_buffer_.data() + this->rx_offset_,
                                      this->rx_buffer_.size() - this->rx_offset_, (TickType_t) 0);
      this->rx_offset_ += n;
      if (this->rx_offset_ >= this->rx_buffer_.size()) {
        this->rx_buffer_.clear();
        this->rx_offset_ = 0;
      } else if (this->rx_offset_ > 8192) {
        this->rx_buffer_.erase(this->rx_buffer_.begin(), this->rx_buffer_.begin() + this->rx_offset_);
        this->rx_offset_ = 0;
      }
    } else {
      // Puffer leer: Speaker stoppen, wenn nichts mehr nachkommt und nichts mehr klingt.
      should_stop = this->speaker_->is_running() && this->last_audio_rx_ms_ != 0 &&
                    (millis() - this->last_audio_rx_ms_ > 1500) && !this->speaker_->has_buffered_data();
    }
  }
  if (should_stop) {
    this->speaker_->stop();
  }
}

void Xvf3800Ws::dump_config() {
  ESP_LOGCONFIG(TAG, "XVF3800 WebSocket transport:");
  ESP_LOGCONFIG(TAG, "  URL: %s", this->url_.empty() ? "(none)" : this->url_.c_str());
  ESP_LOGCONFIG(TAG, "  Connected: %s", this->ws_connected_ ? "yes" : "no");
}

void Xvf3800Ws::connect_() {
  if (this->ws_handle_ != nullptr || this->url_.empty()) {
    return;
  }
  esp_websocket_client_config_t cfg = {};
  cfg.uri = this->url_.c_str();
  cfg.disable_auto_reconnect = false;
  cfg.reconnect_timeout_ms = 3000;
  cfg.ping_interval_sec = 30;
  cfg.pingpong_timeout_sec = 60;
  cfg.disable_pingpong_discon = true;
  // TLS (wss://): Zertifikat gegen den ESP-IDF-CA-Bundle pruefen
  cfg.crt_bundle_attach = esp_crt_bundle_attach;

  auto *handle = esp_websocket_client_init(&cfg);
  if (handle == nullptr) {
    ESP_LOGE(TAG, "esp_websocket_client_init failed");
    return;
  }
  this->ws_handle_ = handle;
  esp_websocket_register_events(handle, WEBSOCKET_EVENT_ANY, &Xvf3800Ws::ws_event_handler, this);
  esp_err_t err = esp_websocket_client_start(handle);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "esp_websocket_client_start failed: %d", (int) err);
  }
  this->last_connect_attempt_ms_ = millis();
}

void Xvf3800Ws::ws_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data) {
  auto *self = static_cast<Xvf3800Ws *>(arg);
  self->on_ws_event_(event_id, event_data);
}

void Xvf3800Ws::on_ws_event_(int32_t event_id, void *event_data) {
  switch (event_id) {
    case WEBSOCKET_EVENT_CONNECTED:
      this->ws_connected_ = true;
      ESP_LOGI(TAG, "WebSocket connected");
      break;
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
    case WEBSOCKET_EVENT_ERROR:
      if (this->ws_connected_) {
        ESP_LOGW(TAG, "WebSocket disconnected");
      }
      this->ws_connected_ = false;
      this->phase_ = 0;
      break;
    case WEBSOCKET_EVENT_DATA: {
      auto *d = static_cast<esp_websocket_event_data_t *>(event_data);
      if (d == nullptr || d->data_len <= 0 || d->data_ptr == nullptr) {
        break;
      }
      if (d->op_code == 0x02) {
        this->handle_binary_(reinterpret_cast<const uint8_t *>(d->data_ptr), (size_t) d->data_len);
      } else if (d->op_code == 0x01) {
        if (d->payload_offset == 0) {
          this->text_buffer_.clear();
          this->text_expected_ = (size_t) d->payload_len;
        }
        this->text_buffer_.append(d->data_ptr, (size_t) d->data_len);
        if (this->text_buffer_.size() >= this->text_expected_) {
          this->handle_text_(this->text_buffer_);
          this->text_buffer_.clear();
        }
      }
      break;
    }
    default:
      break;
  }
}

void Xvf3800Ws::handle_binary_(const uint8_t *data, size_t len) {
  if (this->speaker_ == nullptr || len == 0) {
    return;
  }
  // Kleiner Jitter-Puffer (~1 s bei 24 kHz/16 bit mono); der Server sendet im Echtzeit-Takt.
  // Wichtig: kein grosser Heap-Puffer - PSRAM ist hier nicht malloc-faehig (SPIRAM_USE_CAPS_ALLOC).
  const size_t kMaxBuffered = 48 * 1024;
  {
    std::lock_guard<std::mutex> lock(this->rx_mutex_);
    if (this->rx_buffer_.size() - this->rx_offset_ + len > kMaxBuffered) {
      return;
    }
    this->rx_buffer_.insert(this->rx_buffer_.end(), data, data + len);
  }
  this->last_audio_rx_ms_ = millis();
}

void Xvf3800Ws::handle_text_(const std::string &text) {
  auto pos = text.find("\"phase\"");
  if (pos == std::string::npos) {
    return;
  }
  pos = text.find(':', pos);
  if (pos == std::string::npos) {
    return;
  }
  auto q1 = text.find('"', pos);
  if (q1 == std::string::npos) {
    return;
  }
  auto q2 = text.find('"', q1 + 1);
  if (q2 == std::string::npos) {
    return;
  }
  std::string phase = text.substr(q1 + 1, q2 - q1 - 1);
  int p = 0;
  if (phase == "listening") {
    p = 1;
  } else if (phase == "thinking") {
    p = 2;
  } else if (phase == "speaking" || phase == "replying") {
    p = 3;
  } else {
    p = 0;
  }
  this->phase_ = p;
  ESP_LOGD(TAG, "phase=%s", phase.c_str());
}

void Xvf3800Ws::on_mic_data_(const std::vector<uint8_t> &data) {
  if (!this->ws_connected_ || this->ws_handle_ == nullptr || data.empty()) {
    return;
  }
  esp_websocket_client_send_bin(
      static_cast<esp_websocket_client_handle_t>(this->ws_handle_),
      reinterpret_cast<const char *>(data.data()), (int) data.size(), pdMS_TO_TICKS(20));
}

}  // namespace xvf3800_ws
}  // namespace esphome
