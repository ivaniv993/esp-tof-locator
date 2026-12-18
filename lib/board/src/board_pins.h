#pragma once

#include <stdint.h>

// LilyGO T3S3 (ESP32-S3FH4R2) with SX1280 2.4 GHz + PA module (H658).
// Pin map from the LilyGO T3-S3 wiki ("SX128x pins").

namespace board {
namespace pins {

// SX1280 radio on its own SPI bus.
constexpr int kRadioSck = 5;
constexpr int kRadioMiso = 3;
constexpr int kRadioMosi = 6;
constexpr int kRadioCs = 7;
constexpr int kRadioReset = 8;
constexpr int kRadioDio1 = 9;
constexpr int kRadioBusy = 36;
// External PA/LNA switch, driven by the firmware (RadioLib setRfSwitchPins).
constexpr int kRadioRxEnable = 21;
constexpr int kRadioTxEnable = 10;

// 0.96" SSD1306 OLED.
constexpr int kI2cSda = 18;
constexpr int kI2cScl = 17;
constexpr uint8_t kOledAddress = 0x3C;

constexpr int kLed = 37;
constexpr int kBootButton = 0;
constexpr int kBatteryAdc = 1;

// microSD (unused for now).
constexpr int kSdCs = 13;
constexpr int kSdMosi = 11;
constexpr int kSdMiso = 2;
constexpr int kSdSck = 14;

}  // namespace pins

// The PA after the SX1280 adds roughly +15 dB. LilyGO recommends driving the
// chip with only 2..5 dBm (about 20 dBm at the antenna); more can damage the
// PA. The radio module clamps every power setting to this value.
constexpr int8_t kRadioChipMaxDbm = 5;

// I2C clock of the OLED bus. The display module tells U8g2 the same clock,
// so U8g2's Wire.setClock() before every transfer never re-times the bus.
// At 100 kHz a full screen takes ~100 ms (`oled clock 400000` tries faster).
constexpr uint32_t kI2cClockHz = 100000;

}  // namespace board
