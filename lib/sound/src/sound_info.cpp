#include "sound_info.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "wav.h"

namespace roro::sound {

namespace {

constexpr size_t kHead = 4096;        // read at the start: a header, and the tags that come first
// Read in one piece, on a heap whose largest block may be 40 KB: 8 KB at most.
constexpr size_t kTagMost = 8192;      // of an ID3v2 tag or a Vorbis comment block: titles come before pictures
constexpr size_t kFindFrameIn = 8192;  // how far past the tags an MP3's first frame is looked for

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t be24(const uint8_t* p) { return uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]; }
uint32_t le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
uint32_t syncsafe(const uint8_t* p) { return uint32_t(p[0] & 0x7F) << 21 | uint32_t(p[1] & 0x7F) << 14 | uint32_t(p[2] & 0x7F) << 7 | (p[3] & 0x7F); }

// Built without exceptions, a std::vector the heap can't give aborts the firmware: these buffers come from
// malloc, and one refused marks the reading short of memory (the storage task reads one file at a time).
thread_local bool shortOfMemory = false;

class Buf {
   public:
    Buf() = default;
    explicit Buf(size_t len) : p_(len ? static_cast<uint8_t*>(std::malloc(len)) : nullptr), n_(p_ ? len : 0) {
        if (len && !p_) shortOfMemory = true;
    }
    Buf(Buf&& o) noexcept : p_(o.p_), n_(o.n_) { o.p_ = nullptr, o.n_ = 0; }
    Buf& operator=(Buf&& o) noexcept {
        std::swap(p_, o.p_), std::swap(n_, o.n_);
        return *this;
    }
    Buf(const Buf&) = delete;
    ~Buf() { std::free(p_); }
    size_t size() const { return n_; }
    bool empty() const { return n_ == 0; }
    uint8_t* data() { return p_; }
    const uint8_t* data() const { return p_; }
    const uint8_t& operator[](size_t i) const { return p_[i]; }
    void shrink(size_t n) { n_ = std::min(n, n_); }

   private:
    uint8_t* p_ = nullptr;
    size_t n_ = 0;
};

Buf readSome(const ReadAt& read, uint64_t offset, size_t len) {
    Buf buf(len);
    if (!buf.empty()) buf.shrink(read(offset, buf.data(), len));
    return buf;
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out += char(cp);
    else if (cp < 0x800) {
        out += char(0xC0 | cp >> 6);
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | cp >> 12);
        out += char(0x80 | (cp >> 6 & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | cp >> 18);
        out += char(0x80 | (cp >> 12 & 0x3F));
        out += char(0x80 | (cp >> 6 & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\0' || s.back() == ' ')) s.pop_back();
    size_t start = 0;
    while (start < s.size() && s[start] == ' ') start++;
    return s.substr(start);
}

// An ID3v2 text frame's content (its encoding byte first) as UTF-8: the first string, when there are several.
std::string id3Text(const uint8_t* p, size_t n) {
    if (n < 1) return "";
    uint8_t encoding = p[0];
    p++, n--;
    std::string out;
    if (encoding == 0) {  // ISO-8859-1
        for (size_t i = 0; i < n && p[i]; i++) appendUtf8(out, p[i]);
    } else if (encoding == 3) {  // UTF-8
        for (size_t i = 0; i < n && p[i]; i++) out += char(p[i]);
    } else {  // UTF-16, with a byte-order mark (1) or big-endian (2)
        bool big = encoding == 2;
        size_t i = 0;
        if (encoding == 1 && n >= 2) {
            if (p[0] == 0xFE && p[1] == 0xFF) big = true, i = 2;
            else if (p[0] == 0xFF && p[1] == 0xFE) i = 2;
        }
        for (; i + 1 < n; i += 2) {
            uint32_t u = big ? uint32_t(p[i]) << 8 | p[i + 1] : uint32_t(p[i + 1]) << 8 | p[i];
            if (!u) break;
            if (u >= 0xD800 && u < 0xDC00 && i + 3 < n) {  // a surrogate pair
                uint32_t lo = big ? uint32_t(p[i + 2]) << 8 | p[i + 3] : uint32_t(p[i + 3]) << 8 | p[i + 2];
                if (lo >= 0xDC00 && lo < 0xE000) {
                    u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    i += 2;
                }
            }
            appendUtf8(out, u);
        }
    }
    return trimmed(out);
}

// The tag's size, header included, when there is an ID3v2 tag at `p`; 0 otherwise.
uint32_t id3Size(const uint8_t* p, size_t n) {
    if (n < 10 || std::memcmp(p, "ID3", 3) != 0 || p[3] == 0xFF || p[4] == 0xFF) return 0;
    for (int i = 6; i < 10; i++)
        if (p[i] & 0x80) return 0;
    return 10 + syncsafe(p + 6) + ((p[5] & 0x10) ? 10 : 0);  // the footer, in version 4
}

// Title and artist from an ID3v2 tag (versions 2, 3 and 4), `tag` being its start.
void readId3(const Buf& tag, SoundInfo& out) {
    if (tag.size() < 10) return;
    uint8_t version = tag[3], flags = tag[5];
    if (flags & 0x80) return;  // unsynchronised throughout: rare, and its frames would need undoing first
    size_t pos = 10;
    if ((flags & 0x40) && version >= 3 && tag.size() >= 14) {  // an extended header, skipped
        uint32_t ext = version == 4 ? syncsafe(&tag[10]) : be32(&tag[10]) + 4;
        pos += ext;
    }
    size_t idLen = version == 2 ? 3 : 4, headLen = version == 2 ? 6 : 10;
    while (pos + headLen <= tag.size()) {
        const uint8_t* f = &tag[pos];
        if (f[0] == 0) break;  // padding
        uint32_t size = version == 2 ? be24(f + 3) : version == 4 ? syncsafe(f + 4) : be32(f + 4);
        size_t body = pos + headLen;
        if (size == 0 || body + size > tag.size()) break;
        std::string id(reinterpret_cast<const char*>(f), idLen);
        bool compressedOrEncrypted = version >= 3 && (version == 4 ? (f[9] & 0x0C) : (f[9] & 0xC0));
        if (!compressedOrEncrypted) {
            if (out.title.empty() && (id == "TIT2" || id == "TT2")) out.title = id3Text(&tag[body], size);
            if (out.artist.empty() && (id == "TPE1" || id == "TP1")) out.artist = id3Text(&tag[body], size);
        }
        pos = body + size;
    }
}

// An MPEG audio frame header (Layer III only: the decoder's).
struct MpegHeader {
    uint32_t bitrate = 0, sampleRate = 0, samplesPerFrame = 0, length = 0;
    uint8_t channels = 0;
    bool mpeg1 = false;
};

bool mpegHeader(const uint8_t* p, MpegHeader& h) {
    if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0) return false;
    int version = (p[1] >> 3) & 3;  // 0: 2.5, 2: 2, 3: 1
    int layer = (p[1] >> 1) & 3;    // 1: III
    int bitrateIndex = p[2] >> 4, rateIndex = (p[2] >> 2) & 3, padding = (p[2] >> 1) & 1;
    if (version == 1 || layer != 1 || bitrateIndex == 0 || bitrateIndex == 15 || rateIndex == 3) return false;
    static const uint16_t kBitrate1[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static const uint16_t kBitrate2[15] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    static const uint32_t kRate[3] = {44100, 48000, 32000};
    h.mpeg1 = version == 3;
    h.bitrate = (h.mpeg1 ? kBitrate1 : kBitrate2)[bitrateIndex] * 1000u;
    h.sampleRate = kRate[rateIndex] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    h.samplesPerFrame = h.mpeg1 ? 1152 : 576;
    h.length = h.samplesPerFrame / 8 * h.bitrate / h.sampleRate + padding;
    h.channels = (p[3] >> 6) == 3 ? 1 : 2;
    return true;
}

std::string readMp3(const ReadAt& read, uint64_t fileBytes, SoundInfo& out) {
    // ID3v2 tags first (there may be more than one), then the first frame.
    uint64_t pos = 0;
    for (int tags = 0; tags < 4; tags++) {
        auto head = readSome(read, pos, 10);
        uint32_t size = id3Size(head.data(), head.size());
        if (!size) break;
        if (tags == 0) readId3(readSome(read, pos, std::min<size_t>(size, kTagMost)), out);
        pos += size;
    }
    auto buf = readSome(read, pos, kFindFrameIn);
    MpegHeader h;
    size_t at = 0;
    bool found = false;
    for (; at + 4 <= buf.size(); at++) {
        if (!mpegHeader(&buf[at], h)) continue;
        MpegHeader next;  // a frame where the length says the next one is: not a stray pair of bytes
        size_t after = at + h.length;
        if (after + 4 <= buf.size() && !mpegHeader(&buf[after], next)) continue;  // past what was read: taken alone
        found = true;
        break;
    }
    if (!found) return "Not an MP3 this plays (only MPEG Layer III)";
    out.audioStart = pos + at;
    out.audioEnd = fileBytes;
    auto tail = readSome(read, fileBytes >= 128 ? fileBytes - 128 : 0, 128);
    if (tail.size() == 128 && std::memcmp(tail.data(), "TAG", 3) == 0) {
        out.audioEnd -= 128;
        auto latin1 = [](const uint8_t* p) {  // an ID3v1 field: 30 bytes of ISO-8859-1
            std::string o;
            for (int i = 0; i < 30 && p[i]; i++) appendUtf8(o, p[i]);
            return trimmed(o);
        };
        if (out.title.empty()) out.title = latin1(&tail[3]);
        if (out.artist.empty()) out.artist = latin1(&tail[33]);
    }
    out.sampleRate = h.sampleRate;
    out.channels = h.channels;
    out.bits = 16;
    out.bitrate = h.bitrate;
    out.samplesPerFrame = h.samplesPerFrame;
    // A Xing (VBR) or Info (CBR) header in the first frame: the frame count, and a table for seeking.
    size_t side = h.mpeg1 ? (h.channels == 1 ? 17 : 32) : (h.channels == 1 ? 9 : 17);
    size_t x = at + 4 + side;
    if (x + 8 <= buf.size() && (std::memcmp(&buf[x], "Xing", 4) == 0 || std::memcmp(&buf[x], "Info", 4) == 0)) {
        uint32_t flags = be32(&buf[x + 4]);
        size_t field = x + 8;
        uint32_t frames = 0, bytes = 0;
        if ((flags & 1) && field + 4 <= buf.size()) frames = be32(&buf[field]), field += 4;
        if ((flags & 2) && field + 4 <= buf.size()) bytes = be32(&buf[field]), field += 4;
        if ((flags & 4) && field + 100 <= buf.size()) {
            std::memcpy(out.tocBytes, &buf[field], 100);
            out.toc = true;
        }
        if (frames) {
            out.totalSamples = uint64_t(frames) * h.samplesPerFrame;
            uint64_t audio = bytes ? bytes : out.audioEnd - out.audioStart;
            out.bitrate = uint32_t(audio * 8 * h.sampleRate / out.totalSamples);
        }
    }
    if (!out.totalSamples && out.bitrate)
        out.totalSamples = (out.audioEnd - out.audioStart) * 8 * h.sampleRate / out.bitrate;
    if (out.sampleRate > kHighestRate) return "Over 48 kHz: it doesn't play";
    return "";
}

// A Vorbis comment block: TITLE= and ARTIST=, the first of each.
void readVorbisComments(const Buf& b, SoundInfo& out) {
    size_t pos = 0;
    if (b.size() < 8) return;
    pos = 4 + le32(&b[0]);  // the vendor string, skipped
    if (pos + 4 > b.size()) return;
    uint32_t count = le32(&b[pos]);
    pos += 4;
    for (uint32_t i = 0; i < count && pos + 4 <= b.size(); i++) {
        uint32_t len = le32(&b[pos]);
        pos += 4;
        if (pos + len > b.size()) break;
        std::string c(reinterpret_cast<const char*>(&b[pos]), len);
        pos += len;
        size_t eq = c.find('=');
        if (eq == std::string::npos) continue;
        std::string key = c.substr(0, eq);
        for (char& ch : key) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        if (key == "TITLE" && out.title.empty()) out.title = trimmed(c.substr(eq + 1));
        if (key == "ARTIST" && out.artist.empty()) out.artist = trimmed(c.substr(eq + 1));
    }
}

std::string readFlac(const ReadAt& read, uint64_t fileBytes, SoundInfo& out) {
    uint64_t pos = 0;
    auto head = readSome(read, 0, 10);
    if (uint32_t size = id3Size(head.data(), head.size())) {  // some files have one before "fLaC"
        readId3(readSome(read, 0, std::min<size_t>(size, kTagMost)), out);
        pos = size;
    }
    auto magic = readSome(read, pos, 4);
    if (magic.size() < 4 || std::memcmp(magic.data(), "fLaC", 4) != 0) return "Not a FLAC file";
    pos += 4;
    bool streamInfo = false;
    for (bool last = false; !last;) {
        auto bh = readSome(read, pos, 4);
        if (bh.size() < 4) return "The FLAC file is cut short";
        last = bh[0] & 0x80;
        uint8_t type = bh[0] & 0x7F;
        uint32_t len = be24(&bh[1]);
        pos += 4;
        if (type == 0) {
            if (len < 34) return "Not a FLAC file";
            auto si = readSome(read, pos, 34);
            if (si.size() < 34) return "The FLAC file is cut short";
            std::memcpy(out.streamInfo, si.data(), 34);
            streamInfo = true;
        } else if (type == 4) {
            readVorbisComments(readSome(read, pos, std::min<size_t>(len, kTagMost)), out);
        } else if (type == 127) {
            return "Not a FLAC file";
        }
        pos += len;
        if (pos > fileBytes) return "The FLAC file is cut short";
    }
    if (!streamInfo) return "Not a FLAC file";
    const uint8_t* s = out.streamInfo;
    uint32_t minBlock = uint32_t(s[0]) << 8 | s[1];
    out.maxBlockSize = uint32_t(s[2]) << 8 | s[3];
    out.blockSize = minBlock == out.maxBlockSize ? out.maxBlockSize : 0;
    out.sampleRate = uint32_t(s[10]) << 12 | uint32_t(s[11]) << 4 | s[12] >> 4;
    out.channels = ((s[12] >> 1) & 7) + 1;
    out.bits = uint8_t((((s[12] & 1) << 4) | (s[13] >> 4)) + 1);
    out.totalSamples = uint64_t(s[13] & 0x0F) << 32 | be32(&s[14]);
    out.audioStart = pos;
    out.audioEnd = fileBytes;
    if (out.sampleRate == 0) return "Not a FLAC file";
    if (out.totalSamples) out.bitrate = uint32_t((out.audioEnd - out.audioStart) * 8 * out.sampleRate / out.totalSamples);
    if (out.sampleRate > kHighestRate) return "Over 48 kHz: it doesn't play";
    if (out.channels > 2) return "Only mono or stereo plays";
    if (out.maxBlockSize < 16) return "Not a FLAC file";
    return "";
}

// Title (INAM) and artist (IART) from a LIST INFO chunk before the samples.
void readWavInfo(const Buf& head, SoundInfo& out) {
    size_t pos = 12;
    while (pos + 8 <= head.size()) {
        uint32_t len = le32(&head[pos + 4]);
        if (std::memcmp(&head[pos], "data", 4) == 0) break;
        if (std::memcmp(&head[pos], "LIST", 4) == 0 && pos + 12 <= head.size() && std::memcmp(&head[pos + 8], "INFO", 4) == 0) {
            size_t end = std::min<size_t>(pos + 8 + len, head.size()), at = pos + 12;
            while (at + 8 <= end) {
                uint32_t n = le32(&head[at + 4]);
                if (at + 8 + n > end) break;
                std::string text = trimmed(std::string(reinterpret_cast<const char*>(&head[at + 8]), n).c_str());
                if (std::memcmp(&head[at], "INAM", 4) == 0) out.title = text;
                if (std::memcmp(&head[at], "IART", 4) == 0) out.artist = text;
                at += 8 + n + (n & 1);
            }
        }
        pos += 8 + len + (len & 1);
    }
}

std::string readWav(const ReadAt& read, uint64_t fileBytes, SoundInfo& out) {
    auto head = readSome(read, 0, kHead);
    WavInfo w;
    std::string why = readWavHeader(head.data(), head.size(), fileBytes, w);
    if (!why.empty()) return why;
    readWavInfo(head, out);
    out.sampleRate = w.format.sampleRate;
    out.channels = uint8_t(w.format.channels);
    out.bits = uint8_t(w.format.bitsPerSample);
    out.bytesPerFrame = w.format.bytesPerFrame();
    out.audioStart = w.dataOffset;
    out.audioEnd = uint64_t(w.dataOffset) + w.dataBytes;
    out.totalSamples = out.bytesPerFrame ? w.dataBytes / out.bytesPerFrame : 0;
    return "";
}

uint8_t crc8(const uint8_t* p, size_t n) {
    uint8_t crc = 0;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) crc = uint8_t(crc & 0x80 ? (crc << 1) ^ 0x07 : crc << 1);
    }
    return crc;
}

}  // namespace

Format formatOf(const std::string& name) {
    size_t dot = name.rfind('.');
    if (dot == std::string::npos) return Format::None;
    std::string ext = name.substr(dot + 1);
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (ext == "wav") return Format::Wav;
    if (ext == "mp3") return Format::Mp3;
    if (ext == "flac") return Format::Flac;
    return Format::None;
}

const char* formatName(Format f) {
    switch (f) {
        case Format::Wav: return "WAV";
        case Format::Mp3: return "MP3";
        case Format::Flac: return "FLAC";
        default: return "";
    }
}

uint32_t SoundInfo::durationMs() const {
    if (!sampleRate) return 0;
    return uint32_t(totalSamples * 1000 / sampleRate);
}

std::string readSoundInfo(Format format, const ReadAt& read, uint64_t fileBytes, SoundInfo& out) {
    out = SoundInfo{};
    out.format = format;
    shortOfMemory = false;
    std::string why;
    switch (format) {
        case Format::Wav: why = readWav(read, fileBytes, out); break;
        case Format::Mp3: why = readMp3(read, fileBytes, out); break;
        case Format::Flac: why = readFlac(read, fileBytes, out); break;
        default: return "Not a Sound File";
    }
    return shortOfMemory ? "Not enough memory to read it" : why;
}

uint64_t seekByte(const SoundInfo& info, uint32_t ms) {
    uint32_t total = info.durationMs();
    if (ms == 0 || info.audioEnd <= info.audioStart) return info.audioStart;
    uint64_t span = info.audioEnd - info.audioStart;
    uint64_t at = 0;
    switch (info.format) {
        case Format::Wav:
            at = uint64_t(ms) * info.sampleRate / 1000 * info.bytesPerFrame;
            break;
        case Format::Mp3:
            if (info.toc && total) {
                double percent = std::min(99.999, 100.0 * ms / total);
                int i = int(percent);
                double a = info.tocBytes[i], b = i < 99 ? info.tocBytes[i + 1] : 256.0;
                at = uint64_t((a + (b - a) * (percent - i)) / 256.0 * span);
            } else {
                at = uint64_t(ms) * (info.bitrate / 8) / 1000;
            }
            break;
        case Format::Flac:
            at = total ? uint64_t(double(span) * ms / total) : 0;
            break;
        default: break;
    }
    return info.audioStart + std::min(at, span);
}

bool flacFrameAt(const uint8_t* p, size_t n, const SoundInfo& info, uint64_t& sample) {
    if (n < 6 || p[0] != 0xFF || (p[1] & 0xFE) != 0xF8) return false;
    bool variable = p[1] & 1;
    int blockCode = p[2] >> 4, rateCode = p[2] & 0x0F;
    int channels = p[3] >> 4, sizeCode = (p[3] >> 1) & 7;
    if (blockCode == 0 || rateCode == 15 || channels > 10 || sizeCode == 3 || (p[3] & 1)) return false;
    // The coded number, UTF-8-like: the frame's number, or with variable blocks its first sample's.
    size_t pos = 4;
    uint64_t v = p[pos];
    int more = 0;
    if (!(v & 0x80)) more = 0;
    else if ((v & 0xE0) == 0xC0) v &= 0x1F, more = 1;
    else if ((v & 0xF0) == 0xE0) v &= 0x0F, more = 2;
    else if ((v & 0xF8) == 0xF0) v &= 0x07, more = 3;
    else if ((v & 0xFC) == 0xF8) v &= 0x03, more = 4;
    else if ((v & 0xFE) == 0xFC) v &= 0x01, more = 5;
    else if (v == 0xFE) v = 0, more = 6;
    else return false;
    pos++;
    for (int i = 0; i < more; i++, pos++) {
        if (pos >= n || (p[pos] & 0xC0) != 0x80) return false;
        v = v << 6 | (p[pos] & 0x3F);
    }
    if (blockCode == 6) pos += 1;
    else if (blockCode == 7) pos += 2;
    if (rateCode == 12) pos += 1;
    else if (rateCode == 13 || rateCode == 14) pos += 2;
    if (pos >= n || crc8(p, pos) != p[pos]) return false;
    if (variable || !info.blockSize) sample = v;
    else sample = v * info.blockSize;
    return true;
}

std::string lengthText(uint32_t ms) {
    uint32_t s = ms / 1000, h = s / 3600, m = s / 60 % 60;
    char out[16];
    if (h) std::snprintf(out, sizeof out, "%u:%02u:%02u", unsigned(h), unsigned(m), unsigned(s % 60));
    else std::snprintf(out, sizeof out, "%u:%02u", unsigned(s / 60), unsigned(s % 60));
    return out;
}

}  // namespace roro::sound
