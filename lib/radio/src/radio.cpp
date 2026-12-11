#include "radio.h"

#include <Arduino.h>
// RadioLib.h emits a #warning whenever ARDUINO_USB_CDC_ON_BOOT is set. It is
// about RadioLib's own debug output across sleep, which this firmware uses
// neither of, and GCC 8 cannot silence #warning with a diagnostic pragma, so
// the macro is hidden for this one include (RadioLib.h uses it for nothing
// else).
#pragma push_macro("ARDUINO_USB_CDC_ON_BOOT")
#undef ARDUINO_USB_CDC_ON_BOOT
#include <RadioLib.h>
#pragma pop_macro("ARDUINO_USB_CDC_ON_BOOT")
#include <SPI.h>
#include <soc/gpio_reg.h>
#include <soc/soc.h>

#include "board_pins.h"
#include "phy.h"

namespace radio {

namespace {

static_assert(board::pins::kRadioTxEnable < 32 && board::pins::kRadioRxEnable < 32,
              "the RF switch ISR writes GPIO_OUT_W1TS/W1TC, valid for GPIO 0..31");

constexpr uint32_t kTxBit = 1u << board::pins::kRadioTxEnable;
constexpr uint32_t kRxBit = 1u << board::pins::kRadioRxEnable;

// ---------------------------------------------------------- RF switch ----
// Plain register writes: callable from ISRs, a few CPU cycles each.
// TX and RX enable are never high at the same time.

inline void IRAM_ATTR switchRx() {
  REG_WRITE(GPIO_OUT_W1TC_REG, kTxBit);
  REG_WRITE(GPIO_OUT_W1TS_REG, kRxBit);
}

inline void IRAM_ATTR switchTx() {
  REG_WRITE(GPIO_OUT_W1TC_REG, kRxBit);
  REG_WRITE(GPIO_OUT_W1TS_REG, kTxBit);
}

inline void IRAM_ATTR switchOff() { REG_WRITE(GPIO_OUT_W1TC_REG, kTxBit | kRxBit); }

enum Dio1Action : uint8_t { kActNone = 0, kActToRx = 1, kActToTx = 2 };

volatile uint8_t dio1Action = kActNone;   // what the next DIO1 edge does
volatile bool timerArmed = false;         // master fallback switch pending
volatile uint8_t switchedBy = 0;          // ranging::Switch of the last flip

void IRAM_ATTR onDio1() {
  const uint8_t action = dio1Action;
  dio1Action = kActNone;
  if (action == kActToRx) {
    timerArmed = false;
    switchRx();
    switchedBy = static_cast<uint8_t>(ranging::Switch::Irq);
  } else if (action == kActToTx) {
    switchTx();
  }
}

void IRAM_ATTR onTimer() {
  if (!timerArmed) return;
  timerArmed = false;
  dio1Action = kActNone;
  switchRx();
  switchedBy = static_cast<uint8_t>(ranging::Switch::Timer);
}

hw_timer_t* switchTimer = nullptr;

void armTimer(uint32_t us) {
  if (switchTimer == nullptr) return;
  timerStop(switchTimer);
  timerWrite(switchTimer, 0);
  timerAlarmWrite(switchTimer, us, false);
  timerArmed = true;
  timerAlarmEnable(switchTimer);
  timerStart(switchTimer);
}

void disarm() {
  timerArmed = false;
  dio1Action = kActNone;
  if (switchTimer != nullptr) timerStop(switchTimer);
}

// --------------------------------------------------------------- chip ----

// SX1280 with access to the protected RadioLib helpers, so that ranging can
// be started with our own IRQ routing and RF switch timing.
class Chip : public SX1280 {
 public:
  explicit Chip(Module* mod) : SX1280(mod) {}

  struct Plan {
    uint16_t irqMask;
    uint16_t dio1Mask;
    void (*beforeStart)();  // called right before SetTx/SetRx
    void (*afterStart)();   // called right after SetTx/SetRx
  };

  // Same sequence as SX1280::startRanging() in RadioLib 7.8.1 (datasheet
  // 14.5.1), with the IRQ routing and the start hooks from `plan`.
  int16_t startRangingWith(bool master, uint32_t addr, const Plan& plan) {
    const uint8_t modem = getPacketType();
    if (modem != RADIOLIB_SX128X_PACKET_TYPE_LORA && modem != RADIOLIB_SX128X_PACKET_TYPE_RANGING) {
      return RADIOLIB_ERR_WRONG_MODEM;
    }
    int16_t state = standby();
    RADIOLIB_ASSERT(state);
    if (modem == RADIOLIB_SX128X_PACKET_TYPE_LORA) {
      state = setPacketType(RADIOLIB_SX128X_PACKET_TYPE_RANGING);
      RADIOLIB_ASSERT(state);
    }
    state = setModulationParams(spreadingFactor, bandwidth, codingRateLoRa);
    RADIOLIB_ASSERT(state);
    state = setPacketParamsLoRa(preambleLengthLoRa, headerType, payloadLen, crcLoRa);
    RADIOLIB_ASSERT(state);

    if (!master) {
      // check all 32 address bits (register 0x931 bits 7:6 = 3)
      uint8_t reg = 0;
      state = readRegister(RADIOLIB_SX128X_REG_SLAVE_RANGING_ADDRESS_WIDTH, &reg, 1);
      RADIOLIB_ASSERT(state);
      reg = (reg & 0b00111111) | 0b11000000;
      state = writeRegister(RADIOLIB_SX128X_REG_SLAVE_RANGING_ADDRESS_WIDTH, &reg, 1);
      RADIOLIB_ASSERT(state);
    }

    const uint8_t addrBuf[] = {static_cast<uint8_t>(addr >> 24), static_cast<uint8_t>(addr >> 16),
                               static_cast<uint8_t>(addr >> 8), static_cast<uint8_t>(addr)};
    state = writeRegister(master ? RADIOLIB_SX128X_REG_MASTER_RANGING_ADDRESS_BYTE_3
                                 : RADIOLIB_SX128X_REG_SLAVE_RANGING_ADDRESS_BYTE_3,
                          addrBuf, 4);
    RADIOLIB_ASSERT(state);

    state = setDioIrqParams(plan.irqMask, plan.dio1Mask);
    RADIOLIB_ASSERT(state);
    state = clearIrqStatus();
    RADIOLIB_ASSERT(state);

    // Default calibration from Semtech AN1200.29 (as in RadioLib):
    // rows 406.25 / 812.5 / 1625 kHz, columns SF5..SF10.
    static const uint16_t kCal[3][6] = {{10299, 10271, 10244, 10242, 10230, 10246},
                                        {11486, 11474, 11453, 11426, 11417, 11401},
                                        {13308, 13493, 13528, 13515, 13430, 13376}};
    const int sfIndex = (spreadingFactor >> 4) - 5;
    if (sfIndex < 0 || sfIndex > 5) return RADIOLIB_ERR_INVALID_SPREADING_FACTOR;
    int row = 0;
    switch (bandwidth) {
      case RADIOLIB_SX128X_LORA_BW_406_25: row = 0; break;
      case RADIOLIB_SX128X_LORA_BW_812_50: row = 1; break;
      case RADIOLIB_SX128X_LORA_BW_1625_00: row = 2; break;
      default: return RADIOLIB_ERR_INVALID_BANDWIDTH;
    }
    const uint16_t cal = kCal[row][sfIndex];
    const uint8_t calBuf[] = {static_cast<uint8_t>(cal >> 8), static_cast<uint8_t>(cal)};
    state = writeRegister(RADIOLIB_SX128X_REG_RANGING_CALIBRATION_MSB, calBuf, 2);
    RADIOLIB_ASSERT(state);

    state = setRangingRole(master ? RADIOLIB_SX128X_RANGING_ROLE_MASTER : RADIOLIB_SX128X_RANGING_ROLE_SLAVE);
    RADIOLIB_ASSERT(state);

    if (plan.beforeStart != nullptr) plan.beforeStart();
    state = master ? setTx(RADIOLIB_SX128X_TX_TIMEOUT_NONE) : setRx(RADIOLIB_SX128X_RX_TIMEOUT_INF);
    if (plan.afterStart != nullptr) plan.afterStart();
    return state;
  }

  uint16_t irqStatus() { return getIrqStatus(); }

  int32_t rangingRssiRaw() {
    uint8_t value = 0;
    if (readRegister(RADIOLIB_SX128X_REG_RANGING_RSSI, &value, 1) != RADIOLIB_ERR_NONE) return -1;
    return value;
  }
};

Module radioModule(board::pins::kRadioCs, board::pins::kRadioDio1, board::pins::kRadioReset,
                   board::pins::kRadioBusy, SPI);
Chip chip(&radioModule);

// Master TX->RX switch time for the current exchange, set before starting.
uint32_t masterSwitchAtUs = 0;

void masterBeforeStart() { switchTx(); }
void masterAfterStart() { armTimer(masterSwitchAtUs); }
void slaveBeforeStart() { switchRx(); }

}  // namespace

bool Sx1280Radio::fail(int code) {
  lastError_ = code;
  return false;
}

void Sx1280Radio::idle() {
  disarm();
  switchOff();
  state_ = State::Idle;
}

bool Sx1280Radio::begin(const Params& params) {
  pinMode(board::pins::kRadioTxEnable, OUTPUT);
  pinMode(board::pins::kRadioRxEnable, OUTPUT);
  switchOff();

  SPI.begin(board::pins::kRadioSck, board::pins::kRadioMiso, board::pins::kRadioMosi,
            board::pins::kRadioCs);

  params_ = params;
  appliedPower_ = ranging::clampChipPower(params.powerDbm, board::kRadioChipMaxDbm);
  const int16_t state =
      chip.begin(static_cast<float>(params.freqMhz), static_cast<float>(params.bwKhz),
                 static_cast<uint8_t>(params.sf), 7, RADIOLIB_SX128X_SYNC_WORD_PRIVATE,
                 static_cast<int8_t>(appliedPower_), ranging::kPreambleSymbols);
  if (state != RADIOLIB_ERR_NONE) {
    ok_ = false;
    return fail(state);
  }

  if (switchTimer == nullptr) {
    switchTimer = timerBegin(0, 80, true);  // 80 MHz APB / 80 = 1 µs ticks
    timerAttachInterrupt(switchTimer, &onTimer, true);
    timerStop(switchTimer);
  }
  chip.setDio1Action(onDio1);
  ok_ = true;
  lastError_ = 0;
  return true;
}

bool Sx1280Radio::configure(const Params& params) {
  if (!ok_) return begin(params);
  abort();
  params_ = params;
  appliedPower_ = ranging::clampChipPower(params.powerDbm, board::kRadioChipMaxDbm);
  int16_t state = chip.setFrequency(static_cast<float>(params.freqMhz));
  if (state == RADIOLIB_ERR_NONE) state = chip.setBandwidth(static_cast<float>(params.bwKhz));
  if (state == RADIOLIB_ERR_NONE) state = chip.setSpreadingFactor(static_cast<uint8_t>(params.sf));
  if (state == RADIOLIB_ERR_NONE) state = chip.setOutputPower(static_cast<int8_t>(appliedPower_));
  if (state != RADIOLIB_ERR_NONE) return fail(state);
  lastError_ = 0;
  return true;
}

bool Sx1280Radio::startMaster(uint32_t address) {
  if (!ok_) return fail(RADIOLIB_ERR_CHIP_NOT_FOUND);
  if (state_ != State::Idle) abort();

  Chip::Plan plan = {RADIOLIB_SX128X_IRQ_RANGING_MASTER_RES_VALID | RADIOLIB_SX128X_IRQ_RANGING_MASTER_TIMEOUT,
                     RADIOLIB_SX128X_IRQ_RANGING_MASTER_RES_VALID, nullptr, nullptr};
  switchedBy = static_cast<uint8_t>(ranging::Switch::None);
  switch (params_.rfsw) {
    case config::RfSwitch::Auto:
      // TxDone on DIO1 flips to RX if the chip raises it in ranging mode;
      // the timer does it otherwise.
      plan.irqMask |= RADIOLIB_SX128X_IRQ_TX_DONE;
      plan.dio1Mask = RADIOLIB_SX128X_IRQ_TX_DONE;
      plan.beforeStart = masterBeforeStart;
      plan.afterStart = masterAfterStart;
      masterSwitchAtUs = ranging::masterSwitchUs(params_.sf, params_.bwKhz, params_.trimUs);
      dio1Action = kActToRx;
      break;
    case config::RfSwitch::HoldRx: switchRx(); break;
    case config::RfSwitch::HoldTx: switchTx(); break;
    case config::RfSwitch::Off: switchOff(); break;
  }

  const int16_t state = chip.startRangingWith(true, address, plan);
  if (state != RADIOLIB_ERR_NONE) {
    abort();
    return fail(state);
  }
  state_ = State::Master;
  return true;
}

bool Sx1280Radio::startSlave(uint32_t address) {
  if (!ok_) return fail(RADIOLIB_ERR_CHIP_NOT_FOUND);
  if (state_ != State::Idle) abort();

  Chip::Plan plan = {RADIOLIB_SX128X_IRQ_RANGING_SLAVE_RESP_DONE | RADIOLIB_SX128X_IRQ_RANGING_SLAVE_REQ_DISCARD,
                     RADIOLIB_SX128X_IRQ_RANGING_SLAVE_RESP_DONE, nullptr, nullptr};
  switch (params_.rfsw) {
    case config::RfSwitch::Auto:
      // "request valid" comes one symbol before the response is sent.
      plan.irqMask |= RADIOLIB_SX128X_IRQ_RANGING_SLAVE_REQ_VALID;
      plan.dio1Mask = RADIOLIB_SX128X_IRQ_RANGING_SLAVE_REQ_VALID;
      plan.beforeStart = slaveBeforeStart;
      dio1Action = kActToTx;
      break;
    case config::RfSwitch::HoldRx: switchRx(); break;
    case config::RfSwitch::HoldTx: switchTx(); break;
    case config::RfSwitch::Off: switchOff(); break;
  }

  const int16_t state = chip.startRangingWith(false, address, plan);
  if (state != RADIOLIB_ERR_NONE) {
    abort();
    return fail(state);
  }
  state_ = State::Slave;
  return true;
}

ranging::Event Sx1280Radio::poll(ranging::Result* result) {
  if (state_ == State::Idle) return ranging::Event::None;
  const uint16_t irq = chip.irqStatus();

  if (state_ == State::Master) {
    if (irq & RADIOLIB_SX128X_IRQ_RANGING_MASTER_RES_VALID) {
      ranging::Result r;
      r.rssiRaw = chip.rangingRssiRaw();
      r.sw = static_cast<ranging::Switch>(switchedBy);
      idle();
      // Same order as RadioLib's range() + getRangingResult().
      int16_t state = chip.finishRanging();
      r.raw = chip.getRangingResultRaw();
      if (state != RADIOLIB_ERR_NONE) {
        lastError_ = state;
        return ranging::Event::Error;
      }
      if (result != nullptr) *result = r;
      return ranging::Event::MasterDone;
    }
    if (irq & RADIOLIB_SX128X_IRQ_RANGING_MASTER_TIMEOUT) {
      abort();
      return ranging::Event::MasterTimeout;
    }
    return ranging::Event::None;
  }

  // Slave
  if (irq & RADIOLIB_SX128X_IRQ_RANGING_SLAVE_RESP_DONE) {
    abort();
    return ranging::Event::SlaveDone;
  }
  if (irq & RADIOLIB_SX128X_IRQ_RANGING_SLAVE_REQ_DISCARD) {
    abort();
    return ranging::Event::SlaveDiscard;
  }
  return ranging::Event::None;
}

void Sx1280Radio::abort() {
  idle();
  if (ok_) (void)chip.finishRanging();
}

}  // namespace radio
