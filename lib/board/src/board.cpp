#include "board.h"

#include <Arduino.h>
#include <Wire.h>
#include <esp_mac.h>
#include <esp_system.h>

namespace board {

void begin() {
  Serial.begin(115200);
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
  // Serial is the USB-Serial/JTAG port here. Never block the main loop when no host has the USB port open.
  Serial.setTxTimeoutMs(0);
#endif
  pinMode(pins::kLed, OUTPUT);
  digitalWrite(pins::kLed, LOW);
  pinMode(pins::kBootButton, INPUT_PULLUP);
  Wire.begin(pins::kI2cSda, pins::kI2cScl);
}

void heartbeat(uint32_t nowMs, uint32_t periodMs) {
  if (periodMs == 0) return;
  // Short flash at the start of every period.
  const bool on = (nowMs % periodMs) < (periodMs / 10);
  digitalWrite(pins::kLed, on ? HIGH : LOW);
}

const char* macString() {
  static char text[18] = {0};
  if (text[0] == '\0') {
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3],
             mac[4], mac[5]);
  }
  return text;
}

void macBytes(uint8_t out[6]) { esp_read_mac(out, ESP_MAC_WIFI_STA); }

const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_EXT: return "external";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_DEEPSLEEP: return "deep-sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    default: return "unknown";
  }
}

}  // namespace board
