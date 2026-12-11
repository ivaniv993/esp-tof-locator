#include "phy.h"

#include <math.h>

namespace ranging {

namespace {
constexpr double kRequestExtraSymbols = 35.25;   // datasheet example, see phy.h
constexpr double kResponseSymbols = 15.0;        // Nranging_symbols, datasheet 7.5.4.1
constexpr double kSilenceSymbols = 2.0;          // Nranging_symbol_delay, datasheet 7.5.4.1
constexpr int kMinChipPowerDbm = -18;
}  // namespace

double rawToMeters(int32_t raw, double bwKhz) {
  return static_cast<double>(raw) * 150.0 / (4096.0 * (bwKhz / 1000.0));
}

double symbolUs(int sf, double bwKhz) {
  return static_cast<double>(1L << sf) / (bwKhz / 1000.0);
}

double masterTxUs(int sf, double bwKhz, uint16_t preamble) {
  return (preamble + kRequestExtraSymbols) * symbolUs(sf, bwKhz);
}

uint32_t masterSwitchUs(int sf, double bwKhz, int32_t trimUs, uint16_t preamble) {
  const double us = masterTxUs(sf, bwKhz, preamble) + 0.5 * symbolUs(sf, bwKhz) + trimUs;
  return us < 1.0 ? 1u : static_cast<uint32_t>(lround(us));
}

uint32_t exchangeTimeoutMs(int sf, double bwKhz, uint16_t preamble) {
  const double exchangeUs =
      masterTxUs(sf, bwKhz, preamble) + (kSilenceSymbols + kResponseSymbols) * symbolUs(sf, bwKhz);
  const double ms = 4.0 * exchangeUs / 1000.0;
  return ms < 20.0 ? 20u : static_cast<uint32_t>(ceil(ms));
}

int clampChipPower(int dbm, int maxDbm) {
  if (dbm > maxDbm) return maxDbm;
  if (dbm < kMinChipPowerDbm) return kMinChipPowerDbm;
  return dbm;
}

}  // namespace ranging
