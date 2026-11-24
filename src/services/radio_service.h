#pragma once

#include "platform/out.h"
#include "platform/radio_hal.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>

#include "airtime.h"
#include "loratap.h"
#include "radio_plan.h"
#include "scan_presets.h"
#include "service.h"

class Sx1262;  // RadioLib's SX1262, with its status and error commands reachable (radio_service.cpp)
class Module;

namespace roro {

// One received packet, as the Radio Service keeps it.
struct RadioPacket {
    uint32_t seq = 0;  // 1, 2, 3… since boot
    uint32_t ms = 0;  // millis() when it was read (the Clock is read on the main loop, not here)
    lora::RxInfo rx;
    float frequencyError = 0;  // Hz
    bool crcOk = true;
    uint8_t len = 0;
    uint8_t data[255];
};

// One Sweep pass (M3, Q98): the strongest of three instantaneous RSSI readings at each step.
struct SweepFrame {
    static constexpr size_t kMaxSteps = 160;
    uint32_t seq = 0;  // 1, 2, 3… per pass
    uint32_t fromHz = 0, stepHz = 0;
    uint16_t steps = 0;
    uint16_t passMs = 0;  // how long the pass took
    int8_t dbm[kMaxSteps];
};

// The LoRa radio on the Cap (CONTEXT.md: Radio Service; docs/milestones/M3.md). One task owns the
// SX1262 and does all its SPI traffic, behind the bus lock the SD card uses (Q93); the main loop
// only posts requests, and DIO1's interrupt only wakes the task. The radio listens while someone
// asks it to (Q100) and sleeps otherwise.
//
// **Transmitting (M5)** goes through transmit() and nothing else: only once the region is confirmed
// (allowTransmit) and the clock is set (Q308), only on MeshCore's settings while the mesh has the
// radio, at +22 dBm (Q315), and never past MESH_AIRTIME_CAP_PERMILLE of any hour (Q305), whatever asks.
//
// Two kinds of users share it (M4, Q291): the Scanner's (its App, a Capture, `lora rx`), on the
// settings the Scanner chose, and the Mesh Service, always on MeshCore's (Q292). On the same settings
// both read the same packets; otherwise the Scanner has the radio and the mesh is paused, and says so.
class RadioService : public Service {
   public:
    enum Client : uint8_t { App = 1, Capture = 2, Console = 4, Mesh = 8 };
    static constexpr uint8_t kScannerClients = App | Capture | Console;
    static constexpr uint32_t kNoiseEveryMs = 500;  // instantaneous RSSI while listening

    struct Config {
        uint32_t frequencyHz;
        float bandwidthKHz;
        uint8_t spreadingFactor, codingRate, syncWord;
        uint16_t preamble;
        const char* name;  // the preset's, or "Custom"
    };
    struct Counters {
        uint32_t packets, crcErrors, radioErrors, restarts;
        // Seen in the IRQ status at each noise sample (every 500 ms). Preamble detections include
        // false alarms in noise (M3: more on an empty frequency than on LongFast); headers don't.
        uint32_t preambles, headers, headerErrors;
    };

    RadioService();
    const char* name() const override { return "radio"; }
    uint32_t tickIntervalMs() const override { return 100; }
    void start() override;
    void tick(uint32_t nowMs) override;

    bool present() const { return present_; }
    bool listening() const { return listening_; }
    void listen(Client client, bool on);
    Config config() const;  // the Scanner's chosen settings
    Config tuned() const;   // what the radio listens on now: the Scanner's, or the mesh's

    // Transmitting (M5, Q305, Q315). From the main loop; the radio task sends it, then listens again.
    static constexpr int8_t kTxPowerDbm = 22;  // Q315: the SX1262's most, inside 500 mW e.r.p.
    enum class TxResult : uint8_t { Queued, NotAllowed, NoClock, NoRadio, NotOnMesh, Busy, BadLength, OverBudget };
    static const char* txResultText(TxResult r);
    TxResult transmit(const uint8_t* data, size_t len, uint32_t* waitMs = nullptr);
    bool txBusy() const { return txPending_; }  // queued or going out
    uint32_t txSent() const { return txSent_; }  // packets that went out
    void allowTransmit(bool on) { txAllowed_ = on; }  // the region is confirmed (Settings)
    bool transmitAllowed() const { return txAllowed_; }
    // Whether the Clock has the time (Q308), asked by transmit() on the main loop. Set by main from the
    // Clock Service; until it is, nothing goes out.
    std::function<bool()> clockKnown;
    uint32_t airtimeUsedMs() const;  // in the last hour
    uint32_t airtimeWaitMs(uint32_t airtime) const;  // until that much more fits
    bool meshPaused() const { return meshPaused_; }  // the mesh wants the radio and doesn't have it
    // Listening on the mesh's settings: what transmit() asks before taking a packet for it.
    bool onMesh() const;
    lora::TxState txState() const;  // what admitTransmit() decides on, as it is now
    void setPreset(const lora::ScanPreset& preset);
    void setConfig(const Config& config);  // custom settings (Q95), named "Custom"

    uint32_t received() const { return seq_; }  // seq of the newest packet
    uint32_t lastPacketMs() const { return lastPacketMs_; }  // millis(), 0 before the first
    bool packet(uint32_t seq, RadioPacket& out) const;  // false once it has left the ring
    uint32_t available() const;  // packets in the ring: seqs received()-available()+1 to received()
    size_t ringSize() const { return ringSize_; }  // lora::kScannerRing, or kMeshRing for the mesh alone
    float noiseFloor() const { return noise_; }
    Counters counters() const {
        return {packets_, crcErrors_, radioErrors_, restarts_, preambles_, headers_, headerErrors_};
    }

    // Sweep (Q98, Q99): takes the radio across a band, pausing the Sniffer (its packets are kept)
    // until stopped. EU868 by default: 863 to 870 MHz in 100 kHz steps, measured at 125 kHz. Each who
    // wants one says so for itself, and it goes on while any does (re-check item 11): the noise test
    // ending no longer ends the Scanner App's Sweep, nor `lora sweep off` the noise test's. The band is the
    // last one asked for.
    enum Sweeper : uint8_t { ScannerApp = 1, ConsoleSweep = 2, NoiseTest = 4 };
    void sweep(Sweeper who, bool on, uint32_t fromHz = 863000000, uint32_t toHz = 870000000, uint32_t stepHz = 100000);
    bool sweeping() const { return sweeping_; }
    bool sweepFrame(SweepFrame& out) const;  // the latest pass; false before the first
    uint32_t sweeps() const { return sweepSeq_; }
    void setSweepEcho(bool echo) { sweepEcho_ = echo; }  // a summary on the console every 2 s
    void printSweep(Out& out) const;                   // `lora sweep dump`: the latest pass

    // Debug aids (Q102).
    void printStatus(Out& out) const;
    void setEcho(bool echo);
    void probe(Out& out);  // `lora probe`: runs on the radio task
    // For the noise self-test (issue #20): the chip's regulator as an LDO instead of its DC-DC
    // converter, and receive gain boosted or not. Used the next time the radio is set up.
    void debugOptions(bool ldo, bool boostedGain) {
        ldo_ = ldo;
        boostedGain_ = boostedGain;
    }
    // The antenna switch (the Cap's expander, P0), for the reference "what the chip hears alone".
    // From the main loop only, which owns the I2C bus.
    void debugAntenna(bool on);
    // `lora inject`: a packet into the ring as if received, to test the App and Captures with no
    // transmitter in range. Nothing goes on air.
    void inject(const uint8_t* data, size_t len, float rssi, float snr);

   private:
    enum Notify : uint32_t { kIrq = 1, kRequest = 2 };
    static void taskEntry(void* self);
    static void onDio1();
    void run();
    bool beginRadio(Out* report);
    void applyConfig();
    void startListening();
    void stopListening();
    int16_t receive();
    void readPacket();
    void store(RadioPacket& p);
    void sampleNoise();
    void runProbe();
    void sweepPass();
    void endSweep();
    void wake(Notify why);
    void follow(const lora::RadioPlan& plan);
    void sendPending();
    void setMeshPaused(bool paused);
    void resizeRing(size_t n);
    static Config meshConfig();

    std::unique_ptr<RadioHal> hal_;
    std::unique_ptr<Module> module_;
    std::unique_ptr<Sx1262> radio_;
    TaskHandle_t task_ = nullptr;
    mutable SemaphoreHandle_t lock_;  // the ring and the config
    std::unique_ptr<RadioPacket[]> ring_;
    Config config_;  // the Scanner's
    Config tuned_;   // on the radio; under lock_
    bool present_ = false, expander_ = false;
    bool tcxo_ = true;  // a 1.8 V TCXO, as Meshtastic's TCXO_OPTIONAL: false once begin() needed the crystal
    std::atomic<bool> ldo_{false}, boostedGain_{true};
    std::atomic<uint8_t> clients_{0};
    std::atomic<bool> listening_{false}, probeWanted_{false}, echo_{false}, meshPaused_{false};
    std::atomic<uint32_t> seq_{0}, packets_{0}, crcErrors_{0}, radioErrors_{0}, restarts_{0};
    std::atomic<uint32_t> preambles_{0}, headers_{0}, headerErrors_{0};
    std::atomic<uint32_t> lastPacketMs_{0};
    std::atomic<uint32_t> ringFirst_{1};  // the first seq the current ring can hold
    std::atomic<size_t> ringSize_{lora::kScannerRing};  // the ring's length, or the next one's
    std::atomic<uint8_t> sweepers_{0};  // Sweeper bits: who wants a Sweep
    std::atomic<bool> sweeping_{false};
    std::atomic<uint32_t> sweepFrom_{863000000}, sweepTo_{870000000}, sweepStep_{100000}, sweepSeq_{0};
    SweepFrame frame_;  // under lock_
    lora::AirtimeBudget budget_;  // under lock_
    uint8_t txBuf_[255];
    uint8_t txLen_ = 0;
    std::atomic<bool> txPending_{false}, txAllowed_{false};
    std::atomic<uint32_t> txSent_{0}, txErrors_{0}, txRefused_{0}, lastTxMs_{0};
    std::atomic<float> noise_{0};
    uint32_t lastNoiseMs_ = 0, echoed_ = 0, sweepEchoMs_ = 0;
    bool sweepEcho_ = false;
    Out* probeOut_ = nullptr;
    static RadioService* instance_;
};

}  // namespace roro
