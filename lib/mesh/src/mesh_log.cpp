#include "mesh_log.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace roro::mesh {

std::string tidyText(const std::string& text) {
    std::string out = text;
    for (char& c : out)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return out;
}

bool sameAsCard(const ChannelMessage& kept, const ChannelMessage& card) {
    if (kept.own != card.own || kept.senderTimestamp != card.senderTimestamp || kept.heardUtc != card.heardUtc ||
        kept.text.size() != card.text.size())
        return false;
    for (size_t i = 0; i < kept.text.size(); ++i) {  // tidyText's rule, without a copy
        char c = kept.text[i];
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        if (c != card.text[i]) return false;
    }
    return true;
}

namespace {

// The fields of a tab-separated line; the last one keeps any tabs left (there are none once tidied).
std::vector<std::string> fields(const std::string& line, size_t count) {
    std::vector<std::string> out;
    size_t start = 0;
    while (out.size() + 1 < count) {
        size_t tab = line.find('\t', start);
        if (tab == std::string::npos) break;
        out.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    out.push_back(line.substr(start));
    return out;
}

bool number(const std::string& s, long long& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtoll(s.c_str(), &end, 10);
    return *end == 0;
}

bool decimal(const std::string& s, float& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtof(s.c_str(), &end);
    return *end == 0;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// An advert's field (Q481): bytes as hex, one at least, kMaxAdvertBytes at most.
bool advertHex(const std::string& s) {
    if (s.empty() || s.size() % 2 != 0 || s.size() > 2 * kMaxAdvertBytes) return false;
    for (char c : s)
        if (hexDigit(c) < 0) return false;
    return true;
}

}  // namespace

std::string NodeRecord::keyHex() const { return key.hex(); }

std::string NodeRecord::shortKey() const { return key.hex(4); }

const char* nodeTypeName(uint8_t type) {
    switch (type) {
        case 1: return "chat";
        case 2: return "repeater";
        case 3: return "room";
        case 4: return "sensor";
        default: return "?";
    }
}

// heardUtc  key  advertTimestamp  type  lat  lon  L|-[F]  rssi  snr  hops  since  [advert]  name
namespace {

// A node's permissions in its line (M7, Q422), a letter each, in this order.
struct PermissionLetter {
    uint8_t bit;
    char letter;
};
constexpr PermissionLetter kPermissionLetters[] = {
    {kPermTelemetry, 't'}, {kPermLocation, 'l'}, {kPermEnvironment, 'e'}, {kPermCli, 'c'}};

// "L" or "-", "F" for a favourite, then the permissions' letters; false if it isn't that.
bool parseMarks(const std::string& s, NodeRecord& n) {
    if (s.empty() || (s[0] != 'L' && s[0] != '-')) return false;
    n.hasLocation = s[0] == 'L';
    size_t i = 1;
    n.favourite = i < s.size() && s[i] == 'F';
    if (n.favourite) ++i;
    n.permissions = 0;
    for (const PermissionLetter& p : kPermissionLetters)
        if (i < s.size() && s[i] == p.letter) {
            n.permissions |= p.bit;
            ++i;
        }
    return i == s.size();
}

}  // namespace

// L|-[F][t][l][e][c]: F a favourite (Q336); t, l, e, c the permissions (M7, Q422). A line without
// permissions is as before them; an older firmware refuses one with some, and keeps the node's
// earlier line or waits for its next advert. since: a room's last post (Q342); a line from before it
// has no such field. advert: the advert as received, in hex (M7 step 3, Q481), only in a line written for
// one, so a line without it reads as before; an older firmware takes the hex for the start of the name.
std::string formatNodeLine(const NodeRecord& n, const uint8_t* advert, size_t advertLen) {
    std::string marks(1, n.hasLocation ? 'L' : '-');
    if (n.favourite) marks += 'F';
    for (const PermissionLetter& p : kPermissionLetters)
        if (n.permissions & p.bit) marks += p.letter;
    char head[200];
    std::snprintf(head, sizeof head, "%lu\t%s\t%lu\t%u\t%ld\t%ld\t%s\t%d\t%.1f\t%u\t", (unsigned long)n.heardUtc,
                  n.keyHex().c_str(), (unsigned long)n.advertTimestamp, n.type, (long)n.lat, (long)n.lon,
                  marks.c_str(), n.rssi, n.snr, n.hops);
    char since[16];
    std::snprintf(since, sizeof since, "%lu\t", (unsigned long)n.syncSince);
    std::string out = head;
    out.reserve(out.size() + 16 + (advert ? 2 * advertLen + 1 : 0) + n.name.size());
    out += since;
    if (advert && advertLen) {
        static const char kDigits[] = "0123456789abcdef";
        for (size_t i = 0; i < advertLen; ++i) {
            out += kDigits[advert[i] >> 4];
            out += kDigits[advert[i] & 0x0f];
        }
        out += '\t';
    }
    return out + tidyText(n.name);
}

bool parseNodeLine(const std::string& line, NodeRecord& out, std::vector<uint8_t>* advert) {
    // 13 fields with an advert (Q481), 12 since Q342, 11 before (no "since"): a name has no tabs, so the count
    // tells which.
    std::vector<std::string> f = fields(line, 13);
    std::string hex;
    if (f.size() == 13) {
        hex = std::move(f[11]);
        f.erase(f.begin() + 11);
        if (!advertHex(hex)) return false;
    }
    long long since = 0;
    if (f.size() == 12) {
        if (!number(f[10], since)) return false;
        f.erase(f.begin() + 10);
    }
    NodeRecord n;
    if (f.size() != 11 || !parseMarks(f[6], n)) return false;
    if (!PublicKey::fromHex(f[1], n.key)) return false;
    long long v[7];
    const int at[7] = {0, 2, 3, 4, 5, 7, 9};
    for (int i = 0; i < 7; ++i)
        if (!number(f[at[i]], v[i])) return false;
    if (!decimal(f[8], n.snr)) return false;
    n.heardUtc = static_cast<uint32_t>(v[0]);
    n.advertTimestamp = static_cast<uint32_t>(v[1]);
    n.type = static_cast<uint8_t>(v[2]);
    n.lat = static_cast<int32_t>(v[3]);
    n.lon = static_cast<int32_t>(v[4]);
    n.rssi = static_cast<int16_t>(v[5]);
    n.hops = static_cast<uint8_t>(v[6]);
    n.name = f[10];
    n.syncSince = static_cast<uint32_t>(since);
    out = n;
    if (advert) {
        advert->clear();
        advert->reserve(hex.size() / 2);
        for (size_t i = 0; i < hex.size(); i += 2)
            advert->push_back(static_cast<uint8_t>(hexDigit(hex[i]) << 4 | hexDigit(hex[i + 1])));
    }
    return true;
}

void LastAdvert::line(const std::string& line) {
    // The key is the second field: another node's line is skipped without being parsed.
    size_t tab = line.find('\t');
    if (tab == std::string::npos || line.compare(tab + 1, keyHex_.size(), keyHex_) != 0) return;
    NodeRecord n;
    std::vector<uint8_t> advert;
    if (!parseNodeLine(line, n, &advert) || advert.empty()) return;
    if (!advert_.empty() && n.advertTimestamp < timestamp_) return;
    timestamp_ = n.advertTimestamp;
    advert_ = std::move(advert);
}

NodeRecord mergeNodeLines(const NodeRecord& kept, const NodeRecord& later) {
    NodeRecord out = later.advertTimestamp >= kept.advertTimestamp ? later : kept;
    out.syncSince = std::max(kept.syncSince, later.syncSince);
    return out;
}

NodeRecord mergeCardNodeLines(const NodeRecord& kept, const NodeRecord& later, uint32_t startUtc) {
    NodeRecord out = mergeNodeLines(kept, later);
    if (startUtc && later.heardUtc >= startUtc) {
        out.favourite = out.favourite || kept.favourite;
        out.permissions = static_cast<uint8_t>(out.permissions | kept.permissions);
    }
    return out;
}

const char* messageStateText(MessageState s) {
    switch (s) {
        case MessageState::Received: return "";
        case MessageState::Sending: return "sending";
        case MessageState::Sent: return "sent";
        case MessageState::Delivered: return "delivered";
        case MessageState::Failed: return "failed";
        case MessageState::Repeated: return "heard repeated";
    }
    return "";
}

namespace {

// The state's word in the files (Q338): stable, unlike messageStateText's.
const char* stateWord(MessageState s) {
    switch (s) {
        case MessageState::Sending: return "sending";
        case MessageState::Sent: return "sent";
        case MessageState::Delivered: return "delivered";
        case MessageState::Failed: return "failed";
        case MessageState::Repeated: return "repeated";
        default: return "";
    }
}

bool stateOfWord(const std::string& w, MessageState& out) {
    for (MessageState s : {MessageState::Sending, MessageState::Sent, MessageState::Delivered, MessageState::Failed,
                           MessageState::Repeated})
        if (w == stateWord(s)) return out = s, true;
    return false;
}

}  // namespace

// heardUtc  senderTimestamp  rssi  snr  hops|me[:state]|=state  text
std::string formatMessageLine(const ChannelMessage& m) {
    char head[96];
    if (m.own)
        std::snprintf(head, sizeof head, "%lu\t%lu\t0\t0.0\tme:%s\t", (unsigned long)m.heardUtc,
                      (unsigned long)m.senderTimestamp, stateWord(m.state));
    else
        std::snprintf(head, sizeof head, "%lu\t%lu\t%d\t%.1f\t%u\t", (unsigned long)m.heardUtc,
                      (unsigned long)m.senderTimestamp, m.rssi, m.snr, m.hops);
    return head + tidyText(m.text);
}

std::string directFileName(const PublicKey& node) { return "dm-" + node.hex(4) + ".log"; }

bool parseMessageLine(const std::string& line, uint8_t channel, ChannelMessage& out) {
    std::vector<std::string> f = fields(line, 6);
    if (f.size() != 6) return false;
    long long heard, sent, rssi, hops = 0;
    ChannelMessage m;
    m.own = f[4] == "me" || f[4].rfind("me:", 0) == 0;
    if (!number(f[0], heard) || !number(f[1], sent) || !number(f[2], rssi) || !decimal(f[3], m.snr) ||
        (!m.own && !number(f[4], hops)))
        return false;
    if (m.own) {
        m.state = MessageState::Sent;  // a bare "me", from before Q338
        if (f[4].size() > 3 && !stateOfWord(f[4].substr(3), m.state)) return false;
    }
    m.channel = channel;
    m.heardUtc = static_cast<uint32_t>(heard);
    m.senderTimestamp = static_cast<uint32_t>(sent);
    m.rssi = static_cast<int16_t>(rssi);
    m.hops = static_cast<uint8_t>(hops);
    m.text = f[5];
    out = m;
    return true;
}

std::string formatStatusLine(const ChannelMessage& m, uint32_t nowUtc) {
    char line[64];
    std::snprintf(line, sizeof line, "%lu\t%lu\t0\t0.0\t=%s\t", (unsigned long)nowUtc, (unsigned long)m.senderTimestamp,
                  stateWord(m.state));
    return line;
}

bool parseStatusLine(const std::string& line, uint32_t& senderTimestamp, MessageState& state) {
    std::vector<std::string> f = fields(line, 6);
    long long sent;
    if (f.size() != 6 || f[4].size() < 2 || f[4][0] != '=' || !number(f[1], sent)) return false;
    if (!stateOfWord(f[4].substr(1), state)) return false;
    senderTimestamp = static_cast<uint32_t>(sent);
    return true;
}

void HistoryReader::line(const std::string& line) {
    uint32_t sent;
    MessageState state;
    if (parseStatusLine(line, sent, state)) {
        for (auto it = messages_.rbegin(); it != messages_.rend(); ++it)
            if (it->own && it->senderTimestamp == sent) {
                it->state = state;
                break;
            }
        return;
    }
    ChannelMessage m;
    if (!parseMessageLine(line, channel_, m)) return;
    messages_.push_back(std::move(m));
    if (messages_.size() > keep_) messages_.pop_front();
}

std::deque<ChannelMessage>& HistoryReader::messages() {
    for (ChannelMessage& m : messages_)
        if (m.own && m.state == MessageState::Sending) m.state = MessageState::Failed;
    return messages_;
}

MessageHistory::MessageHistory(size_t channels, size_t perChannel, size_t maxBytes)
    : perChannel_(perChannel), maxBytes_(maxBytes) {
    reset(channels);
}

void MessageHistory::reset(size_t channels) {
    lists_.assign(channels, {});
    serials_.assign(channels, {});
    bytes_ = 0;
}

void MessageHistory::remap(const std::vector<int>& from) {
    std::vector<std::deque<ChannelMessage>> lists(from.size());
    std::vector<std::deque<uint32_t>> serials(from.size());
    bytes_ = 0;
    for (size_t i = 0; i < from.size(); ++i) {
        int old = from[i];
        if (old < 0 || static_cast<size_t>(old) >= lists_.size()) continue;
        lists[i] = std::move(lists_[old]);
        serials[i] = std::move(serials_[old]);
        for (ChannelMessage& m : lists[i]) {
            m.channel = static_cast<uint8_t>(i);
            bytes_ += m.text.size();
        }
    }
    lists_ = std::move(lists);
    serials_ = std::move(serials);
}

void MessageHistory::add(ChannelMessage m) {
    if (m.channel >= lists_.size()) return;
    bytes_ += m.text.size();
    serials_[m.channel].push_back(next_++);
    lists_[m.channel].push_back(std::move(m));
    if (lists_[m.channel].size() > perChannel_) {
        bytes_ -= lists_[m.channel].front().text.size();
        lists_[m.channel].pop_front();
        serials_[m.channel].pop_front();
    }
    while (bytes_ > maxBytes_) dropOldest();
}

bool MessageHistory::update(uint32_t id, MessageState state, const ChannelMessage** found, size_t* channel) {
    if (!id) return false;
    for (size_t c = 0; c < lists_.size(); ++c)
        for (ChannelMessage& m : lists_[c])
            if (m.own && m.id == id) {
                m.state = state;
                if (found) *found = &m;
                if (channel) *channel = c;
                return true;
            }
    return false;
}

MessageHistory::Kept MessageHistory::takeKept() {
    Kept kept{std::move(lists_), std::move(serials_)};
    reset(kept.lists.size());
    return kept;
}

bool MessageHistory::putRestored(const Kept& kept, ChannelMessage& m) {
    if (m.channel < kept.lists.size())
        for (const ChannelMessage& k : kept.lists[m.channel])
            if (sameAsCard(k, m)) return false;
    add(std::move(m));
    return true;
}

// Back in the order they came (the smallest serial first, across the channels), each moved, so the
// oldest anywhere is still the first to go.
void MessageHistory::putKept(Kept& kept) {
    for (;;) {
        size_t next = kept.lists.size();
        for (size_t c = 0; c < kept.lists.size(); ++c)
            if (!kept.serials[c].empty() &&
                (next == kept.lists.size() || kept.serials[c].front() < kept.serials[next].front()))
                next = c;
        if (next == kept.lists.size()) return;
        add(std::move(kept.lists[next].front()));
        kept.lists[next].pop_front();
        kept.serials[next].pop_front();
    }
}

void DirectHistory::add(const PublicKey& node, const std::string& name, ChannelMessage m, bool unread) {
    auto it = threads_.begin();
    while (it != threads_.end() && it->node != node) ++it;
    Thread t;
    if (it != threads_.end()) {
        t = std::move(*it);
        threads_.erase(it);
    } else {
        t.node = node;
    }
    if (!name.empty()) t.name = name;
    bytes_ += m.text.size();
    t.messages.push_back(std::move(m));
    if (unread) ++t.unread;
    if (t.messages.size() > perThread_) {
        bytes_ -= t.messages.front().text.size();
        t.messages.pop_front();
    }
    threads_.push_front(std::move(t));
    while (threads_.size() > kThreads) {
        for (auto& old : threads_.back().messages) bytes_ -= old.text.size();
        threads_.pop_back();
    }
    // Too much text: the oldest messages of the least recent threads go first.
    for (auto t2 = threads_.rbegin(); bytes_ > maxBytes_ && t2 != threads_.rend(); ++t2)
        while (bytes_ > maxBytes_ && t2->messages.size() > 1) {
            bytes_ -= t2->messages.front().text.size();
            t2->messages.pop_front();
        }
}

// The card's get the room the conversations kept leave: added by add() in it, the least recent are cut
// first, each to its newest, before any kept one has to go for them.
DirectHistory::Kept DirectHistory::takeKept() {
    Kept kept{std::move(threads_), maxBytes_};
    threads_.clear();
    maxBytes_ = bytes_ < maxBytes_ ? maxBytes_ - bytes_ : 0;
    bytes_ = 0;
    return kept;
}

bool DirectHistory::putRestored(const Kept& kept, const PublicKey& node, const std::string& name, ChannelMessage& m) {
    for (const Thread& t : kept.threads)
        if (t.node == node) {
            for (const ChannelMessage& k : t.messages)
                if (sameAsCard(k, m)) return false;
            break;
        }
    add(node, name, std::move(m), false);
    return true;
}

// The least recent first, so the most recent is first again; none cut for the bytes: they were kept
// within them, and the card's beside them were cut as far as they can be.
void DirectHistory::putKept(Kept& kept) {
    maxBytes_ = SIZE_MAX;
    while (!kept.threads.empty()) {
        Thread& t = kept.threads.back();
        int unread = t.unread;
        bool any = !t.messages.empty();
        while (!t.messages.empty()) {
            add(t.node, t.name, std::move(t.messages.front()), false);
            t.messages.pop_front();
        }
        if (any) threads_.front().unread = unread;
        kept.threads.pop_back();
    }
    maxBytes_ = kept.maxBytes;
}

bool DirectHistory::update(uint32_t id, MessageState state, const ChannelMessage** found, const Thread** thread) {
    if (!id) return false;
    for (Thread& t : threads_)  // most recent first, and in each the newest first
        for (auto m = t.messages.rbegin(); m != t.messages.rend(); ++m)
            if (m->own && m->id == id && (m->state == MessageState::Sending || m->state == MessageState::Sent)) {
                m->state = state;
                if (found) *found = &*m;
                if (thread) *thread = &t;
                return true;
            }
    return false;
}

const DirectHistory::Thread* DirectHistory::find(const PublicKey& node) const {
    for (const Thread& t : threads_)
        if (t.node == node) return &t;
    return nullptr;
}

void DirectHistory::markRead(const PublicKey& node) {
    for (Thread& t : threads_)
        if (t.node == node) t.unread = 0;
}

int DirectHistory::totalUnread() const {
    int n = 0;
    for (const Thread& t : threads_) n += t.unread;
    return n;
}

void MessageHistory::dropOldest() {
    size_t oldest = lists_.size();
    for (size_t c = 0; c < lists_.size(); ++c)
        if (!serials_[c].empty() && (oldest == lists_.size() || serials_[c].front() < serials_[oldest].front()))
            oldest = c;
    if (oldest == lists_.size()) {
        bytes_ = 0;
        return;
    }
    bytes_ -= lists_[oldest].front().text.size();
    lists_[oldest].pop_front();
    serials_[oldest].pop_front();
}

}  // namespace roro::mesh
