#include "services/radio_service.h"

#include <M5Unified.h>
#include <RadioLib.h>
#include <driver/gpio.h>

#include <algorithm>
#include <new>

#include "meshtastic_header.h"
#include "sweep_view.h"
#include "platform/console.h"
#include "platform/pins.h"
#include "platform/clock.h"

// RadioLib keeps the chip's GetStatus and GetDeviceErrors protected: what a failed transmission
// needs to say why (M5 step 1).
class Sx1262 : public SX1262 {
   public:
    using SX1262::SX1262;
    using SX126x::getStatus;
    using SX126x::getDeviceErrors;
    using SX126x::clearDeviceErrors;
};

namespace roro {

namespace {

// The Cap's PI4IOE5V6408: its P0 connects the antenna; at power-on it's an input and the receiver
// is deaf (M3 step 1, measured). Only touched from the main loop, which owns the I2C bus.
constexpr uint8_t kExpander = 0x43;
constexpr uint32_t kI2cFreq = 400000;
enum ExpanderReg : uint8_t { kId = 0x01, kDirection = 0x03, kOutput = 0x05, kHighZ = 0x07, kInput = 0x0F };

bool antennaOn() {
    auto& i2c = M5.In_I2C;
    if (!i2c.scanID(kExpander, kI2cFreq)) return false;
    i2c.writeRegister8(kExpander, kOutput, i2c.readRegister8(kExpander, kOutput, kI2cFreq) | 1, kI2cFreq);
    i2c.writeRegister8(kExpander, kHighZ, i2c.readRegister8(kExpander, kHighZ, kI2cFreq) & ~1, kI2cFreq);
    i2c.writeRegister8(kExpander, kDirection, i2c.readRegister8(kExpander, kDirection, kI2cFreq) | 1, kI2cFreq);
    return true;
}

// Below this the receiver hears only itself: the antenna path is open (step 1: -111.9 dBm).
constexpr float kDeafBelow = -108.0f;

}  // namespace

RadioService* RadioService::instance_ = nullptr;

RadioService::RadioService() : lock_(xSemaphoreCreateMutex()) {
    lora::ScanPreset p = lora::scanPreset(lora::kDefaultScanPreset);
    config_ = {p.frequencyHz, p.bwKHz, p.sf, p.cr, p.syncWord, p.preamble, p.name};
    tuned_ = config_;
}

RadioService::Config RadioService::meshConfig() {
    lora::RadioSettings m = lora::meshSettings();
    return {m.frequencyHz, m.bwKHz, m.sf, m.cr, m.syncWord, m.preamble, "MeshCore"};
}

void RadioService::start() {
    instance_ = this;
    expander_ = antennaOn();
    // Each SPI transaction takes the bus the card shares (platform/spi_bus.h) for itself.
    hal_.reset(new RadioHal());
    module_.reset(new Module(hal_.get(), pins::kLoraCs, pins::kLoraIrq, pins::kLoraReset, pins::kLoraBusy));
    radio_.reset(new Sx1262(module_.get()));
    // Above the main loop and the other Services' tasks, so a packet is read before the next.
    xTaskCreatePinnedToCore(taskEntry, "radio", 4096, this, 2, &task_, 1);  // peak 2.0 KB (M3 step 3)
}

void RadioService::taskEntry(void* self) { static_cast<RadioService*>(self)->run(); }

void IRAM_ATTR RadioService::onDio1() {
    BaseType_t woken = pdFALSE;
    if (instance_ && instance_->task_) xTaskNotifyFromISR(instance_->task_, kIrq, eSetBits, &woken);
    portYIELD_FROM_ISR(woken);
}

void RadioService::wake(Notify why) {
    if (task_) xTaskNotify(task_, why, eSetBits);
}

bool RadioService::beginRadio(Out* report) {
    Config c = tuned();
    ConfigLoRa_t config;  // RadioLib 8: in Hz
    config.frequency = c.frequencyHz;
    config.bandwidth = lora::bandwidthHz(c.bandwidthKHz);
    config.spreadingFactor = c.spreadingFactor;
    config.codingRate = c.codingRate;
    config.syncWord = c.syncWord;
    config.power = kTxPowerDbm;
    config.preambleLength = c.preamble;
    radio_->tcxoVoltage = tcxo_ ? Voltage1V8 : VoltageNone;
    radio_->useRegulatorLDO = ldo_;
    int16_t state = radio_->begin(config);
    if (state != RADIOLIB_ERR_NONE && tcxo_) {  // Meshtastic's TCXO_OPTIONAL: fall back to the crystal
        if (report) report->printf("lora probe: begin with TCXO 1.8 V: error %d, trying the crystal\n", state);
        tcxo_ = false;
        radio_->tcxoVoltage = VoltageNone;
        state = radio_->begin(config);
    }
    if (state != RADIOLIB_ERR_NONE) {
        if (report) report->printf("lora probe: error %d, no SX1262 found\n", state);
        return false;
    }
    radio_->setDio2AsRfSwitch(true);       // DIO2 selects TX or RX in the switch, as in Meshtastic
    radio_->setCurrentLimit(140);          // +22 dBm needs 140 mA; RadioLib leaves 60 (Q315)
    radio_->setRxBoostedGainMode(boostedGain_);  // about 2 dB more sensitivity for about 2 mA
    return true;
}

void RadioService::run() {
    present_ = beginRadio(nullptr);
    if (present_) radio_->sleep();
    console.printf("radio: %s\n", present_ ? (tcxo_ ? "SX1262 ready (TCXO), asleep" : "SX1262 ready (crystal), asleep")
                                           : "no radio found");
    for (;;) {
        uint32_t bits = 0;
        xTaskNotifyWait(0, UINT32_MAX, &bits,
                        sweepers_ ? pdMS_TO_TICKS(20) : listening_ ? pdMS_TO_TICKS(kNoiseEveryMs) : portMAX_DELAY);
        if (probeWanted_.exchange(false)) {
            bool wasSweeping = sweeping_;
            runProbe();
            // The probe set the chip up on the tuned settings: a Sweep under way sets it up again at its next
            // pass, or it would go on measuring at the mesh's 62.5 kHz instead of 125.
            if (wasSweeping && sweepers_) sweeping_ = false;
        }
        if (!present_) continue;
        uint8_t c = clients_;
        Config scanner = config();
        lora::RadioPlan plan = lora::planRadio(c & kScannerClients, c & Mesh, sweepers_ != 0,
                                               {scanner.frequencyHz, scanner.bandwidthKHz, scanner.spreadingFactor,
                                                scanner.codingRate, scanner.syncWord, scanner.preamble});
        if (plan.sweep) {  // a Sweep has the radio: the Sniffer waits, its packets kept (Q99), and the mesh too
            setMeshPaused(plan.meshPaused);
            sweepPass();
            continue;
        }
        if (sweeping_) endSweep();
        follow(plan);
        if (listening_ && (bits & kIrq)) readPacket();
        if (txPending_) sendPending();
        if (listening_ && nowMs() - lastNoiseMs_ >= kNoiseEveryMs) sampleNoise();
    }
}

// Does what the plan says: listens or sleeps, on the Scanner's settings or the mesh's, with a ring
// of the size the plan asks for. Runs on the radio task.
void RadioService::setMeshPaused(bool paused) {
    if (paused == meshPaused_) return;
    meshPaused_ = paused;
    console.println(paused ? "radio: the mesh is paused, the Scanner has the radio" : "radio: the mesh listens again");
}

void RadioService::follow(const lora::RadioPlan& plan) {
    setMeshPaused(plan.meshPaused);
    if (!plan.listen) {
        if (listening_) stopListening();
        return;
    }
    resizeRing(plan.ring);
    Config want = plan.onScanner ? config() : meshConfig();
    Config now = tuned();
    bool retune = !lora::sameSettings({want.frequencyHz, want.bandwidthKHz, want.spreadingFactor, want.codingRate, want.syncWord, want.preamble},
                                      {now.frequencyHz, now.bandwidthKHz, now.spreadingFactor, now.codingRate, now.syncWord, now.preamble});
    xSemaphoreTake(lock_, portMAX_DELAY);
    tuned_ = want;  // the name may change with the same settings: nothing to restart then
    xSemaphoreGive(lock_);
    if (!listening_ || retune) startListening();
}

// A new length keeps the newest packets that fit; with no ring yet, the next one is made that long.
void RadioService::resizeRing(size_t n) {
    if (n == ringSize_) return;
    if (!ring_) {
        ringSize_ = n;
        return;
    }
    std::unique_ptr<RadioPacket[]> fresh(new (std::nothrow) RadioPacket[n]);
    if (!fresh) return;  // keep the one there is
    xSemaphoreTake(lock_, portMAX_DELAY);
    size_t old = ringSize_;
    uint32_t newest = seq_;
    uint32_t kept = static_cast<uint32_t>(std::min(n, old));
    for (uint32_t k = 0; k < kept && k < newest; ++k) {
        uint32_t s = newest - k;
        if (ring_[s % old].seq == s) fresh[s % n] = ring_[s % old];
    }
    ring_.swap(fresh);
    ringSize_ = n;
    if (newest >= kept) ringFirst_ = std::max<uint32_t>(ringFirst_, newest - kept + 1);  // nothing older is there
    xSemaphoreGive(lock_);
}

void RadioService::startListening() {
    if (!ring_) {
        ring_.reset(new (std::nothrow) RadioPacket[ringSize_]);
        ringFirst_ = seq_ + 1;
        if (!ring_) {
            console.println("radio: not enough memory to listen");
            clients_ = 0;
            return;
        }
    }
    // A full begin (with a reset) each time: the chip comes back from sleep with nothing assumed.
    if (!beginRadio(nullptr)) {
        ++radioErrors_;
        return;
    }
    radio_->setIrqAction(onDio1);
    int16_t state = receive();
    if (state != RADIOLIB_ERR_NONE) {
        ++radioErrors_;
        console.printf("radio: can't receive (error %d)\n", state);
        return;
    }
    if (!listening_) console.printf("radio: listening, %s\n", tuned().name);
    listening_ = true;
    lastNoiseMs_ = 0;
}

void RadioService::stopListening() {
    radio_->clearIrqAction();
    radio_->sleep();
    listening_ = false;
    noise_ = 0;
    xSemaphoreTake(lock_, portMAX_DELAY);
    ring_.reset();  // listening again starts a fresh list; idle costs nothing (Q100, Q103)
    xSemaphoreGive(lock_);
    console.println("radio: asleep");
}

const char* RadioService::txResultText(TxResult r) {
    switch (r) {
        case TxResult::Queued: return "sending";
        case TxResult::NotAllowed: return "not allowed: confirm the region in Settings first";
        case TxResult::NoClock: return "the clock isn't set";
        case TxResult::NoRadio: return "no radio";
        case TxResult::NotOnMesh: return "the radio isn't on the mesh (off, or the Scanner has it)";
        case TxResult::Busy: return "a packet is going out already";
        case TxResult::BadLength: return "1 to 255 bytes";
        case TxResult::OverBudget: return "over the hour's airtime";
    }
    return "?";
}

lora::TxState RadioService::txState() const {
    lora::TxState s;
    s.present = present_;
    s.allowed = txAllowed_;
    s.clockSet = clockKnown && clockKnown();
    s.meshClient = clients_ & Mesh;
    s.listening = listening_;
    s.sweeping = sweeping_;
    s.meshPaused = meshPaused_;
    s.pending = txPending_;
    Config c = tuned();
    s.tuned = {c.frequencyHz, c.bandwidthKHz, c.spreadingFactor, c.codingRate, c.syncWord, c.preamble};
    return s;
}

bool RadioService::onMesh() const { return lora::onMesh(txState()); }

// Everything that would make the radio transmit comes through here (M5): checked, counted against
// the hour, and handed to the radio task. The budget is taken now, so two calls can't both fit.
RadioService::TxResult RadioService::transmit(const uint8_t* data, size_t len, uint32_t* waitMs) {
    if (waitMs) *waitMs = 0;
    switch (lora::admitTransmit(txState(), len, sizeof txBuf_)) {
        case lora::TxVerdict::Ok: break;
        case lora::TxVerdict::NoRadio: return TxResult::NoRadio;
        case lora::TxVerdict::NotAllowed: return TxResult::NotAllowed;
        case lora::TxVerdict::NoClock: return TxResult::NoClock;
        case lora::TxVerdict::BadLength: return TxResult::BadLength;
        case lora::TxVerdict::NotOnMesh: return TxResult::NotOnMesh;
        case lora::TxVerdict::Busy: return TxResult::Busy;
    }
    Config c = tuned();  // the mesh's: admitTransmit() said so
    uint32_t airtime = lora::airtimeMs(len, c.spreadingFactor, c.bandwidthKHz, c.codingRate, c.preamble);
    uint32_t now = nowMs();
    xSemaphoreTake(lock_, portMAX_DELAY);
    bool fits = budget_.fits(now, airtime);
    if (fits) budget_.record(now, airtime);
    else if (waitMs) *waitMs = budget_.waitMs(now, airtime);
    xSemaphoreGive(lock_);
    if (!fits) {
        ++txRefused_;
        return TxResult::OverBudget;
    }
    std::copy(data, data + len, txBuf_);
    txLen_ = static_cast<uint8_t>(len);
    txPending_ = true;
    wake(kRequest);
    return TxResult::Queued;
}

uint32_t RadioService::airtimeUsedMs() const {
    xSemaphoreTake(lock_, portMAX_DELAY);
    uint32_t used = budget_.usedMs(nowMs());
    xSemaphoreGive(lock_);
    return used;
}

uint32_t RadioService::airtimeWaitMs(uint32_t airtime) const {
    xSemaphoreTake(lock_, portMAX_DELAY);
    uint32_t wait = budget_.waitMs(nowMs(), airtime);
    xSemaphoreGive(lock_);
    return wait;
}

// On the radio task: the packet goes out, then the radio listens again. A packet being received at
// that moment is lost; MeshCore's own pacing keeps that rare.
void RadioService::sendPending() {
    if (!listening_ || sweeping_) {  // the mesh lost the radio meanwhile: nothing goes out
        txPending_ = false;
        ++txErrors_;
        return;
    }
    radio_->clearIrqAction();
    // Started here and waited for here, not with RadioLib's transmit(): on a timeout that clears the
    // chip's flags before returning, and they are what says why.
    Config c = tuned();
    uint32_t expected = lora::airtimeMs(txLen_, c.spreadingFactor, c.bandwidthKHz, c.codingRate, c.preamble);
    uint32_t t0 = nowMs();
    int16_t state = radio_->startTransmit(txBuf_, txLen_);
    bool done = false;
    while (state == RADIOLIB_ERR_NONE && !(done = gpio_get_level(static_cast<gpio_num_t>(pins::kLoraIrq))) && nowMs() - t0 < 2 * expected + 200)
        vTaskDelay(1);
    uint32_t took = nowMs() - t0;
    if (state == RADIOLIB_ERR_NONE && done) {
        ++txSent_;
    } else {
        ++txErrors_;
        uint8_t status = radio_->getStatus();  // bits 6-4: the chip's mode (2, 3 standby, 4 FS, 5 RX, 6 TX)
        console.printf("radio: transmit failed (start %d) after %lu ms of %lu expected: IRQ 0x%04X, mode %u, "
                       "command status %u, device errors 0x%04X, BUSY %d\n",
                       state, (unsigned long)took, (unsigned long)expected, (unsigned)radio_->getIrqFlags(),
                       (status >> 4) & 7, (status >> 1) & 7, (unsigned)radio_->getDeviceErrors(),
                       gpio_get_level(static_cast<gpio_num_t>(pins::kLoraBusy)));
        radio_->clearDeviceErrors();
    }
    radio_->finishTransmit();
    lastTxMs_ = took;
    radio_->setIrqAction(onDio1);
    xTaskNotifyStateClear(nullptr);  // the end of the transmission raised DIO1: not a packet
    ulTaskNotifyValueClear(nullptr, UINT32_MAX);
    if (receive() != RADIOLIB_ERR_NONE) ++radioErrors_;
    ++restarts_;
    txPending_ = false;
}

void RadioService::readPacket() {
    RadioPacket p;
    size_t len = std::min<size_t>(radio_->getPacketLength(), sizeof p.data);
    int16_t state = radio_->readData(p.data, len);
    if (state == RADIOLIB_ERR_CRC_MISMATCH) {
        p.crcOk = false;
        ++crcErrors_;
    } else if (state != RADIOLIB_ERR_NONE) {  // a header error or a timeout: nothing to keep
        ++radioErrors_;
        if (receive() != RADIOLIB_ERR_NONE) ++radioErrors_;
        ++restarts_;
        return;
    }
    Config c = tuned();
    p.ms = nowMs();
    p.len = static_cast<uint8_t>(len);
    p.rx.frequencyHz = c.frequencyHz;
    p.rx.bandwidthKHz = c.bandwidthKHz;
    p.rx.spreadingFactor = c.spreadingFactor;
    p.rx.syncWord = c.syncWord;
    p.rx.rssi = radio_->getRSSI();
    p.rx.snr = radio_->getSNR();
    p.rx.noiseFloor = noise_;
    p.frequencyError = radio_->getFrequencyError();
    if (receive() != RADIOLIB_ERR_NONE) ++radioErrors_;
    ++restarts_;

    store(p);
}

void RadioService::store(RadioPacket& p) {
    xSemaphoreTake(lock_, portMAX_DELAY);
    p.seq = seq_ + 1;
    if (ring_) ring_[p.seq % ringSize_] = p;
    seq_ = p.seq;
    xSemaphoreGive(lock_);
    ++packets_;
    lastPacketMs_ = p.ms;
}

void RadioService::debugAntenna(bool on) {
    auto& i2c = M5.In_I2C;
    uint8_t out = i2c.readRegister8(kExpander, kOutput, kI2cFreq);
    i2c.writeRegister8(kExpander, kOutput, on ? (out | 1) : (out & ~1), kI2cFreq);
}

void RadioService::inject(const uint8_t* data, size_t len, float rssi, float snr) {
    if (!listening_) return (void)console.println("lora inject: not listening");
    RadioPacket p;
    Config c = tuned();
    p.ms = nowMs();
    p.len = static_cast<uint8_t>(std::min(len, sizeof p.data));
    std::copy(data, data + p.len, p.data);
    p.rx = {c.frequencyHz, c.bandwidthKHz, c.spreadingFactor, rssi, snr, noise_, c.syncWord};
    store(p);
    console.printf("lora inject: #%lu, %u B\n", (unsigned long)p.seq, p.len);
}

// Continuous receive. Only RX done raises DIO1; preambles and headers are only recorded in the
// IRQ status, which sampleNoise() reads.
int16_t RadioService::receive() {
    return radio_->startReceive(RADIOLIB_SX126X_RX_TIMEOUT_INF,
                                RADIOLIB_IRQ_RX_DEFAULT_FLAGS | (1UL << RADIOLIB_IRQ_PREAMBLE_DETECTED),
                                RADIOLIB_IRQ_RX_DEFAULT_MASK, 0);
}

void RadioService::sampleNoise() {
    lastNoiseMs_ = nowMs();
    noise_ = radio_->getRSSI(false);
    constexpr uint16_t kSeen =
        RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID | RADIOLIB_SX126X_IRQ_HEADER_ERR;
    uint32_t flags = radio_->getIrqFlags();
    if (flags & RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED) ++preambles_;
    if (flags & RADIOLIB_SX126X_IRQ_HEADER_VALID) ++headers_;
    if (flags & RADIOLIB_SX126X_IRQ_HEADER_ERR) ++headerErrors_;
    if (flags & kSeen) radio_->clearIrqFlags(kSeen);  // never RX done: that one is the task's
}

bool RadioService::packet(uint32_t seq, RadioPacket& out) const {
    if (seq == 0 || seq > seq_) return false;
    xSemaphoreTake(lock_, portMAX_DELAY);
    size_t n = ringSize_;
    bool ok = ring_ && seq_ - seq < n && ring_[seq % n].seq == seq;
    if (ok) out = ring_[seq % n];
    xSemaphoreGive(lock_);
    return ok;
}

void RadioService::sweep(Sweeper who, bool on, uint32_t fromHz, uint32_t toHz, uint32_t stepHz) {
    if (on) {
        stepHz = std::max<uint32_t>(stepHz, 10000);
        toHz = std::max(toHz, fromHz);
        toHz = std::min<uint32_t>(toHz, fromHz + stepHz * (SweepFrame::kMaxSteps - 1));
        sweepFrom_ = fromHz, sweepTo_ = toHz, sweepStep_ = stepHz;
    }
    if (on) sweepers_ |= who;
    else sweepers_ &= static_cast<uint8_t>(~who);
    wake(kRequest);
}

bool RadioService::sweepFrame(SweepFrame& out) const {
    if (!sweepSeq_) return false;
    xSemaphoreTake(lock_, portMAX_DELAY);
    out = frame_;
    xSemaphoreGive(lock_);
    return true;
}

// One pass across the band. The first one sets the radio up: the Sniffer is paused, not stopped.
void RadioService::sweepPass() {
    if (!sweeping_) {
        if (listening_) {
            radio_->clearIrqAction();
            listening_ = false;  // paused; startListening() resumes on the same ring
        }
        if (!beginRadio(nullptr)) {
            ++radioErrors_;
            sweepers_ = 0;  // no radio to sweep with: every Sweep ends
            return;
        }
        radio_->setBandwidth(lora::bandwidthHz(125));
        radio_->setSpreadingFactor(7);
        sweeping_ = true;
        console.println("radio: sweeping, the Sniffer is paused");
    }
    uint32_t from = sweepFrom_, to = sweepTo_, step = sweepStep_;
    uint16_t steps = static_cast<uint16_t>((to - from) / step + 1);
    int8_t dbm[SweepFrame::kMaxSteps];
    uint32_t t0 = nowMs();
    for (uint16_t i = 0; i < steps && sweepers_; ++i) {
        radio_->standby();
        // Image calibration is per band and slow; one calibration covers EU868, so skip it per step.
        radio_->setFrequency(from + i * step, i != 0);  // Hz (RadioLib 8)
        radio_->startReceive();
        delayUs(1500);  // RSSI settles
        float best = -200;
        for (int k = 0; k < 3; ++k) {
            best = std::max(best, radio_->getRSSI(false));
            delayUs(300);
        }
        dbm[i] = static_cast<int8_t>(std::clamp(best, -127.0f, 0.0f));
    }
    radio_->standby();
    if (!sweepers_) return;
    xSemaphoreTake(lock_, portMAX_DELAY);
    frame_.seq = sweepSeq_ + 1;
    frame_.fromHz = from;
    frame_.stepHz = step;
    frame_.steps = steps;
    frame_.passMs = static_cast<uint16_t>(nowMs() - t0);
    std::copy(dbm, dbm + steps, frame_.dbm);
    xSemaphoreGive(lock_);
    sweepSeq_ = frame_.seq;
}

void RadioService::endSweep() {
    sweeping_ = false;
    console.println("radio: sweep stopped");
    // With a client, run() listens again next (the Sniffer with its settings and its packets, or the mesh).
    if (!clients_) {
        radio_->sleep();
        xSemaphoreTake(lock_, portMAX_DELAY);
        ring_.reset();
        xSemaphoreGive(lock_);
    }
}

uint32_t RadioService::available() const {
    uint32_t newest = seq_, first = ringFirst_;
    if (!listening_ || newest < first) return 0;
    return std::min<uint32_t>(newest - first + 1, static_cast<uint32_t>(ringSize_));
}

void RadioService::listen(Client client, bool on) {
    if (on) clients_ |= client;
    else clients_ &= ~client;
    wake(kRequest);
}

RadioService::Config RadioService::config() const {
    xSemaphoreTake(lock_, portMAX_DELAY);
    Config c = config_;
    xSemaphoreGive(lock_);
    return c;
}

RadioService::Config RadioService::tuned() const {
    xSemaphoreTake(lock_, portMAX_DELAY);
    Config c = tuned_;
    xSemaphoreGive(lock_);
    return c;
}

void RadioService::setPreset(const lora::ScanPreset& p) {
    xSemaphoreTake(lock_, portMAX_DELAY);
    config_ = {p.frequencyHz, p.bwKHz, p.sf, p.cr, p.syncWord, p.preamble, p.name};
    xSemaphoreGive(lock_);
    wake(kRequest);
}

void RadioService::setConfig(const Config& c) {
    xSemaphoreTake(lock_, portMAX_DELAY);
    config_ = c;
    config_.name = "Custom";
    xSemaphoreGive(lock_);
    wake(kRequest);
}

void RadioService::setEcho(bool echo) {
    echo_ = echo;
    echoed_ = seq_;
    listen(Console, echo);
}

void RadioService::tick(uint32_t nowMs) {
    SweepFrame f;
    if (sweepEcho_ && sweeping_ && nowMs - sweepEchoMs_ >= 2000 && sweepFrame(f)) {
        sweepEchoMs_ = nowMs;
        lora::SweepStats st = lora::summarize(f.dbm, f.steps, f.fromHz, f.stepHz);
        console.printf("sweep: #%lu floor %d, top %d dBm", (unsigned long)f.seq, st.floor, st.top);
        for (auto& p : st.peaks) console.printf(", %.1f MHz %d", p.hz / 1e6, p.dbm);
        console.printf(" (%u ms a pass)\n", f.passMs);
    }
    if (!echo_) return;
    uint32_t n = static_cast<uint32_t>(ringSize_);
    for (uint32_t s = std::max(echoed_ + 1, seq_ > n ? seq_ - n + 1 : 1u); s <= seq_; ++s) {
        RadioPacket p;
        if (!packet(s, p)) continue;
        console.printf("lora: #%lu %u B %.1f dBm SNR %.1f dB%s", (unsigned long)p.seq, p.len, p.rx.rssi, p.rx.snr,
                       p.crcOk ? "" : " (bad CRC)");
        meshtastic::PacketHeader h;
        lora::Protocol protocol = lora::protocolOf(p.rx.syncWord);
        if (protocol == lora::Protocol::MeshCore && p.crcOk) {  // what the Scanner's details show, on one line
            const char* sep = " | ";
            for (auto& l : lora::headerLines(p.data, p.len, protocol)) {
                console.printf("%s%s", sep, l.c_str());
                sep = "; ";
            }
        } else if (protocol == lora::Protocol::Meshtastic && meshtastic::parseHeader(p.data, p.len, h))
            console.printf(" | %s > %s, ch 0x%02X, hops %d/%u%s", meshtastic::nodeId(h.from).c_str(),
                           meshtastic::nodeId(h.to).c_str(), h.channelHash, h.hopsAway(), h.hopStart(),
                           h.viaMqtt() ? ", via MQTT" : "");
        console.println();
    }
    echoed_ = seq_;
}

void RadioService::printSweep(Out& out) const {
    SweepFrame f;
    if (!sweepFrame(f)) return (void)out.println("sweep: none yet (lora sweep on)");
    out.printf("sweep: #%lu, %u steps of %lu kHz from %.3f MHz, %u ms\n", (unsigned long)f.seq, f.steps,
               (unsigned long)(f.stepHz / 1000), f.fromHz / 1e6, f.passMs);
    for (uint16_t i = 0; i < f.steps; i += 8) {
        out.printf("%8.3f", (f.fromHz + i * f.stepHz) / 1e6);
        for (uint16_t k = i; k < f.steps && k < i + 8; ++k) out.printf(" %4d", f.dbm[k]);
        out.println();
    }
}

void RadioService::printStatus(Out& out) const {
    Config c = tuned();
    Counters n = counters();
    out.printf("radio: %s, %s, antenna switch %s\n", present_ ? "SX1262" : "no radio",
               tcxo_ ? "TCXO 1.8 V" : "crystal", expander_ ? "on (expander 0x43 P0)" : "expander missing");
    out.printf("radio: %s, %s %.3f MHz, BW %g kHz, SF %u, CR 4/%u, sync 0x%02X, preamble %u\n",
               sweeping_ ? "sweeping" : listening_ ? "listening" : "asleep", c.name, c.frequencyHz / 1e6, c.bandwidthKHz, c.spreadingFactor,
               c.codingRate, c.syncWord, c.preamble);
    out.printf("radio: clients%s%s%s%s%s, ring of %u\n", clients_ ? "" : " none", clients_ & App ? " App" : "",
               clients_ & Capture ? " Capture" : "", clients_ & Console ? " Console" : "", clients_ & Mesh ? " Mesh" : "",
               (unsigned)ringSize_);
    if (uint8_t w = sweepers_)
        out.printf("radio: a Sweep for%s%s%s\n", w & ScannerApp ? " the LoRa Scanner" : "", w & ConsoleSweep ? " the console" : "",
                   w & NoiseTest ? " the noise test" : "");
    if (clients_ & Mesh) {
        Config s = config();
        if (sweeping_) out.println("radio: the mesh is paused by a Sweep");
        else if (meshPaused_) out.printf("radio: the mesh is paused, the Scanner is on %s\n", s.name);
        else out.println("radio: the mesh is listening");
    }
    out.printf("radio: %lu packets, %lu bad CRC, %lu radio errors, %lu receive restarts\n", (unsigned long)n.packets,
               (unsigned long)n.crcErrors, (unsigned long)n.radioErrors, (unsigned long)n.restarts);
    out.printf("radio: activity (500 ms samples): %lu preambles, %lu headers, %lu bad headers\n",
               (unsigned long)n.preambles, (unsigned long)n.headers, (unsigned long)n.headerErrors);
    if (listening_)
        out.printf("radio: noise floor %.1f dBm%s\n", noise_.load(),
                   noise_ < kDeafBelow ? " (deaf? the antenna path looks open)" : "");
    out.printf("radio: transmit %s, +%d dBm; %lu sent, %lu refused for airtime, %lu failed; the last took %lu ms\n",
               txAllowed_ ? "allowed" : "not allowed (region not confirmed)", kTxPowerDbm, (unsigned long)txSent_.load(),
               (unsigned long)txRefused_.load(), (unsigned long)txErrors_.load(), (unsigned long)lastTxMs_.load());
    out.printf("radio: airtime %.1f s of %.1f s in the last hour (%d.%d%%)\n", airtimeUsedMs() / 1000.0,
               lora::kAirtimeBudgetMs / 1000.0, MESH_AIRTIME_CAP_PERMILLE / 10, MESH_AIRTIME_CAP_PERMILLE % 10);
    if (task_) out.printf("radio: task stack %u B free\n", (unsigned)uxTaskGetStackHighWaterMark(task_));
}

void RadioService::probe(Out& out) {
    // The I2C part here, on the main loop; the radio part on the radio task.
    bool found[120] = {};
    M5.In_I2C.scanID(found, kI2cFreq);
    out.print("lora probe: i2c (internal bus, 8/9):");
    for (int a = 8; a < 120; ++a)
        if (found[a]) out.printf(" 0x%02X", a);
    out.println();
    if (found[kExpander]) {
        auto r = [](uint8_t reg) { return M5.In_I2C.readRegister8(kExpander, reg, kI2cFreq); };
        out.printf("lora probe: expander 0x43 dir %02X out %02X highz %02X in %02X: antenna %s\n", r(kDirection),
                   r(kOutput), r(kHighZ), r(kInput), r(kOutput) & 1 && r(kDirection) & 1 ? "on" : "OFF");
    } else {
        out.println("lora probe: no expander at 0x43: the antenna switch can't be enabled");
    }
    probeOut_ = &out;
    probeWanted_ = true;
    wake(kRequest);
}

void RadioService::runProbe() {
    Out& out = *probeOut_;
    uint32_t t0 = nowMs();
    if (!beginRadio(&out)) return;
    char version[17] = {};
    module_->SPIreadRegisterBurst(RADIOLIB_SX126X_REG_VERSION_STRING, 16, reinterpret_cast<uint8_t*>(version));
    out.printf("lora probe: %s, %s, ready in %u ms\n", version, tcxo_ ? "TCXO 1.8 V" : "crystal (no TCXO)",
               (unsigned)(nowMs() - t0));
    // DIO1 to the task, with no transmitter needed: a 100 ms receive timeout, routed to DIO1.
    radio_->setIrqAction(onDio1);
    uint32_t bits = 0;
    xTaskNotifyWait(0, UINT32_MAX, &bits, 0);  // drop anything pending
    uint32_t sent = nowMs();
    radio_->startReceive(6400, RADIOLIB_IRQ_RX_DEFAULT_FLAGS,
                         (1UL << RADIOLIB_IRQ_RX_DONE) | (1UL << RADIOLIB_IRQ_TIMEOUT), 0);  // 6400 x 15.625 us
    bits = 0;
    xTaskNotifyWait(0, UINT32_MAX, &bits, pdMS_TO_TICKS(500));
    uint32_t flags = radio_->getIrqFlags();
    if (bits & kIrq)
        out.printf("lora probe: DIO1 interrupt works (receive timeout after %u ms)\n", (unsigned)(nowMs() - sent));
    else
        out.printf("lora probe: DIO1 interrupt never came (IRQ status 0x%04X)\n", (unsigned)flags);
    radio_->standby();
    radio_->clearIrqFlags(RADIOLIB_SX126X_IRQ_ALL);
    if (!listening_) radio_->clearIrqAction();
    receive();
    delayMs(20);
    float sum = 0, low = 0, high = -200;
    for (int i = 0; i < 64; ++i) {
        float r = radio_->getRSSI(false);
        sum += r, low = std::min(low, r), high = std::max(high, r);
        delayMs(3);
    }
    float mean = sum / 64;
    out.printf("lora probe: noise %.1f dBm (%.1f to %.1f) at %.3f MHz: %s\n", mean, low, high, tuned().frequencyHz / 1e6,
               mean < kDeafBelow ? "deaf, the antenna path looks open" : "the antenna is connected");
    // Back to what it was doing.
    if (listening_) startListening();
    else radio_->sleep();
    out.println("lora probe: done");
}

}  // namespace roro
