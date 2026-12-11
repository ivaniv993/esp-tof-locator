#pragma once

#include <stdint.h>

// SX1280 ranging arithmetic. Hardware-independent.

namespace ranging {

constexpr uint16_t kPreambleSymbols = 12;  // RadioLib default

// Raw ranging result -> metres (SX1280 datasheet Rev 3.2, table 14-63):
//   d = raw * 150 / (2^12 * BW[MHz])
double rawToMeters(int32_t raw, double bwKhz);

// Duration of one LoRa symbol: 2^SF / BW.
double symbolUs(int sf, double bwKhz);

// Estimated time the master spends transmitting the ranging request.
// Fitted to the datasheet example (7.5.4.1: SF6, 1625 kHz, 12 preamble
// symbols -> 1.86 ms = 47.25 symbols). The symbol count of the request
// header depends on SF, so treat it as a starting point and trim on hardware.
double masterTxUs(int sf, double bwKhz, uint16_t preamble = kPreambleSymbols);

// When the master must switch its PA/LNA from TX to RX, counted from SetTx:
// end of the request plus half of the one-symbol silence before the
// slave's response (datasheet 7.5.3), plus a user trim.
uint32_t masterSwitchUs(int sf, double bwKhz, int32_t trimUs, uint16_t preamble = kPreambleSymbols);

// Software timeout for one whole exchange: about 4x the expected duration
// (request + silence + 15-symbol response), at least 20 ms.
uint32_t exchangeTimeoutMs(int sf, double bwKhz, uint16_t preamble = kPreambleSymbols);

// Limits the SX1280 output power so the PA after it is not overdriven.
int clampChipPower(int dbm, int maxDbm);

}  // namespace ranging
