#pragma once

#include <stdint.h>

#include "ranging.h"
#include "settings.h"

// SX1280 on the LilyGO T3S3 "SX1280 PA" module, driven through RadioLib.
//
// The module has an external PA/LNA whose TXEN/RXEN lines are ESP32 GPIOs.
// RadioLib's startRanging() leaves them alone, so this driver switches them
// itself (config `rfsw`):
//
//   auto  beacon: RX while waiting; the DIO1 interrupt "ranging request
//               valid" flips to TX during the one-symbol silence before the
//               response (SX1280 datasheet 7.5.3).
//         tag:  TX for the request, then RX for the response. The flip comes
//               from TxDone on DIO1 if the chip raises it during ranging, or
//               else from a hardware timer at the estimated end of the request
//               (ranging::masterSwitchUs, tuned with `rfsw_trim`).
//   rx / tx / off  hold one state for the whole exchange (bench diagnostics).
//
// Power: the chip output is clamped to board::kRadioChipMaxDbm to protect
// the PA.

namespace radio {

struct Params {
  double freqMhz = 2450.0;
  int sf = 8;
  double bwKhz = 1625.0;
  int powerDbm = 3;
  config::RfSwitch rfsw = config::RfSwitch::Auto;
  int32_t trimUs = 0;
};

class Sx1280Radio : public ranging::Radio {
 public:
  // Brings up SPI and the chip. False if the SX1280 does not answer.
  bool begin(const Params& params);
  // Applies new parameters (aborts a running exchange).
  bool configure(const Params& params);

  bool ok() const { return ok_; }
  const Params& params() const { return params_; }
  int appliedPowerDbm() const { return appliedPower_; }

  // ranging::Radio
  bool startMaster(uint32_t address) override;
  bool startSlave(uint32_t address) override;
  ranging::Event poll(ranging::Result* result) override;
  void abort() override;
  int lastError() const override { return lastError_; }

 private:
  bool fail(int code);
  void idle();

  enum class State : uint8_t { Idle, Master, Slave };

  Params params_;
  bool ok_ = false;
  int appliedPower_ = 0;
  int lastError_ = 0;
  State state_ = State::Idle;
};

}  // namespace radio
