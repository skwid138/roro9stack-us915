// Two MeshCore nodes talking (test_mesh_messages, test_mesh_serving, test_mesh_admin): each node's packets
// reach the other through a link the test controls, and each records what its node tells the device.
#pragma once

#include <sodium.h>

#include <string>
#include <vector>

#include "mesh_node.h"

namespace pair_test {

using namespace roro::mesh;

inline PublicKey keyOf(const ::mesh::Identity& id) { return PublicKey::fromBytes(id.pub_key); }

struct LinkHost : Host {
    uint32_t ms = 1000, now = 1794320000;
    std::vector<std::vector<uint8_t>> out;  // sent, not yet carried
    uint32_t sentCount = 0;
    uint32_t millis() override { return ms; }
    uint32_t utc() override { return now; }
    void random(uint8_t* o, size_t n) override { randombytes_buf(o, n); }
    bool send(const uint8_t* d, size_t n) override {
        out.emplace_back(d, d + n);
        ++sentCount;
        return true;
    }
    uint32_t airtimeFor(size_t len) override { return 50 + static_cast<uint32_t>(len); }
};

struct Recorder : Listener {
    std::vector<NodeRecord> nodes;
    std::vector<ChannelMessage> channel;
    std::vector<DirectMessage> direct;
    std::vector<SendUpdate> updates;
    void onNode(const NodeRecord& n, bool) override { nodes.push_back(n); }
    void onChannelMessage(const ChannelMessage& m) override { channel.push_back(m); }
    void onDirectMessage(const DirectMessage& m) override { direct.push_back(m); }
    void onSendUpdate(const SendUpdate& u) override { updates.push_back(u); }
    std::vector<LoginResult> logins;
    void onLogin(const LoginResult& r) override { logins.push_back(r); }
    std::vector<std::vector<uint8_t>> paths;
    void onPathUpdated(const PublicKey& key) override { paths.emplace_back(key.data(), key.data() + PublicKey::kSize); }
    bool last(uint32_t id, SendState s) const {
        for (auto it = updates.rbegin(); it != updates.rend(); ++it)
            if (it->id == id) return it->state == s;
        return false;
    }

    // M7: remote commands, telemetry, requests, channel and control data.
    std::vector<DirectMessage> cli;
    void onCliMessage(const DirectMessage& m) override { cli.push_back(m); }
    struct Command {
        NodeRecord node;
        std::string text;
    };
    std::vector<Command> commands;
    std::string reply;  // what each command run answers
    std::string onCliCommand(const NodeRecord& node, const std::string& text) override {
        commands.push_back({node, text});
        return reply;
    }
    struct TelemetryAsked {
        NodeRecord node;
        uint8_t kinds;
        size_t max;
    };
    std::vector<TelemetryAsked> telemetryAsked;
    std::vector<uint8_t> telemetry;  // the LPP bytes given to an allowed request
    size_t onTelemetryRequest(const NodeRecord& node, uint8_t kinds, uint8_t* out, size_t max) override {
        telemetryAsked.push_back({node, kinds, max});
        if (telemetry.size() > max) return 0;
        std::copy(telemetry.begin(), telemetry.end(), out);
        return telemetry.size();
    }
    struct Answer {
        PublicKey node;
        uint32_t tag;
        ResponseKind kind;
        std::vector<uint8_t> data;
    };
    std::vector<Answer> responses;
    void onResponse(const PublicKey& node, uint32_t tag, ResponseKind kind, const uint8_t* data, size_t len) override {
        responses.push_back({node, tag, kind, std::vector<uint8_t>(data, data + len)});
    }
    struct Data {
        uint8_t channel;
        float snr;
        uint8_t pathLen;
        uint16_t type;
        std::vector<uint8_t> data;
    };
    std::vector<Data> channelData;
    void onChannelData(uint8_t channel, float snr, uint8_t pathLen, uint16_t dataType, const uint8_t* data,
                       size_t len) override {
        channelData.push_back({channel, snr, pathLen, dataType, std::vector<uint8_t>(data, data + len)});
    }
    struct Control {
        float snr;
        int16_t rssi;
        std::vector<uint8_t> payload;
    };
    std::vector<Control> control;
    void onControlData(float snr, int16_t rssi, const uint8_t* payload, size_t len) override {
        control.push_back({snr, rssi, std::vector<uint8_t>(payload, payload + len)});
    }

    // M7 step 2: a repeater's administration.
    std::vector<TraceResult> traces;
    void onTrace(const TraceResult& t) override { traces.push_back(t); }
    std::vector<DiscoveredPath> discovered;
    void onPathDiscovered(const DiscoveredPath& d) override { discovered.push_back(d); }
    struct Raw {
        float snr, rssi;
        std::vector<uint8_t> bytes;
    };
    std::vector<Raw> raw;
    void onRawPacket(float snr, float rssi, const uint8_t* bytes, size_t len) override {
        raw.push_back({snr, rssi, std::vector<uint8_t>(bytes, bytes + len)});
    }

    // M7 step 3: each advert's bytes as the node hands them over (Q481), and raw data heard (Q490).
    struct Advert {
        NodeRecord node;
        bool isNew;
        std::vector<uint8_t> raw;
    };
    std::vector<Advert> adverts;
    void onAdvert(const NodeRecord& n, bool isNew, const uint8_t* bytes, size_t len) override {
        adverts.push_back({n, isNew, bytes ? std::vector<uint8_t>(bytes, bytes + len) : std::vector<uint8_t>()});
        onNode(n, isNew);
    }
    struct RawData {
        float snr;
        int16_t rssi;
        std::vector<uint8_t> payload;
    };
    std::vector<RawData> rawData;
    void onRawData(float snr, int16_t rssi, const uint8_t* payload, size_t len) override {
        rawData.push_back({snr, rssi, std::vector<uint8_t>(payload, payload + len)});
    }
};

struct SodiumRng : ::mesh::RNG {
    void random(uint8_t* d, size_t n) override { randombytes_buf(d, n); }
};

struct Side {
    LinkHost host;
    Recorder events;
    MeshNode node{host, events};
    ::mesh::LocalIdentity id;
    explicit Side(SodiumRng& rng) : id(&rng) { node.begin(&id); }
};

struct Pair {
    SodiumRng rng;
    Side a{rng}, b{rng};
    bool carryAtoB = true, carryBtoA = true;
    // Time goes by, 100 ms a pass, packets crossing the link as they are sent.
    void run(int passes = 30) {
        for (int i = 0; i < passes; ++i) {
            a.host.ms += 100;
            b.host.ms += 100;
            a.node.loop();
            b.node.loop();
            for (auto& p : a.host.out)
                if (carryAtoB) b.node.receive(p.data(), p.size(), -60, 10);
            for (auto& p : b.host.out)
                if (carryBtoA) a.node.receive(p.data(), p.size(), -60, 10);
            a.host.out.clear();
            b.host.out.clear();
        }
    }
    void meet() {  // each hears the other's advert
        a.node.advertise(false, "Alice");
        b.node.advertise(false, "Bob");
        run(10);
    }
};

}  // namespace pair_test
