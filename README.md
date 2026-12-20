# oskar-xvf3800-fw

ESPHome-Firmware-Pakete für den Seeed reSpeaker XVF3800 (XIAO ESP32-S3) als
WebSocket-Sprachinterface für Oskar (Pipecat auf Ukko) — ohne microWakeWord.

- `packages/` — vom offiziellen Repo formatBCE/Respeaker-XVF3800-ESPHome-integration
  (Pin a544b35, Release 2026.10.2) abgeleitete Pakete, ohne micro_wake_word
- `components/xvf3800_ws/` — eigener WebSocket-Transport (16 kHz PCM → Ukko,
  24 kHz TTS zurück, Phasen idle/listening/thinking/speaking für den LED-Ring)
- `examples/xvf3800-oskar.yaml` — die Datei, die in ESPHome angelegt wird

Protokoll /xvf (wss://vi.loos-it.cloud/xvf):
  ESP → Ukko: binär PCM s16le mono 16 kHz
  Ukko → ESP: binär PCM s16le mono 24 kHz; Text {"type":"phase","phase":"..."}
