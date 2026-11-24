#pragma once

#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <memory>
#include <functional>
#include <string>

#include "platform/out.h"

namespace roro::card {

// The microSD card: ESP-IDF's SD-over-SPI driver and FatFs, mounted at /sd, on the bus it shares with
// the radio (spi_bus.h). Paths here are the card's own ("/notes/a.txt"), as the firmware has always
// written them; the mount point is added inside. Only the storage task touches the card (ADR 0007).

// Mounts the card, false if there's none or it can't be read. `hz`: the bus clock for it.
bool mount(int csPin, uint32_t hz);
void unmount();
bool mounted();
// FAT32 over the whole card, one partition, as before. The card must not be mounted.
bool format(int csPin, uint32_t hz);

uint64_t totalBytes();
uint64_t usedBytes();
uint64_t cardBytes();   // the card's own size, all of it
bool isSdhc();          // SDHC/SDXC, not standard capacity
// FatFs's drive number for the mounted card ("0:" in its paths), for reading FatFs directly; -1 without.
int drive();
// The card's identity register (CID), the 16 bytes it holds, rebuilt from what the driver read at mount.
bool cid(uint8_t out[16]);

// Why writing last failed (issue #21), counted on top of ESP-IDF's driver: the failed sector writes
// since boot and the driver's error for the last one.
struct Faults {
    uint32_t count = 0;
    int lastError = 0;  // esp_err_t
};
Faults faults();

// A file or a folder on the card, as Arduino's File was used here: copies share the same open file,
// which closes with the last of them (or close()). Text goes in through Out.
class File : public Out {
   public:
    File() = default;
    explicit operator bool() const;
    bool isDirectory() const;
    const char* name() const;  // the last part of the path
    const char* path() const;  // the card's path, as opened

    size_t size();
    time_t getLastWrite();
    size_t position();
    bool seek(size_t pos);
    size_t available();  // what is left to read
    int read();          // one byte, or -1
    size_t read(uint8_t* buf, size_t len);
    std::string readStringUntil(char end);  // without `end`
    // Up to `len` bytes into `buf`, stopping at `end`, which is read but not stored: the count stored.
    size_t readBytesUntil(char end, char* buf, size_t len);

    size_t write(const uint8_t* data, size_t len) override;
    using Out::write;
    void flush();
    void close();

    // In a folder: the next entry (not . or ..), opened as open(path, "r") would; empty at the end.
    File openNextFile();

    struct Impl;

   private:
    explicit File(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}
    std::shared_ptr<Impl> impl_;
    friend File open(const char*, const char*, bool);
};

// mode: "r", "w" (from empty) or "a" (at the end). A folder opens with "r". `createFolders`: make the
// missing folders of the path first.
File open(const char* path, const char* mode = "r", bool createFolders = false);
inline File open(const std::string& path, const char* mode = "r", bool createFolders = false) {
    return open(path.c_str(), mode, createFolders);
}
bool exists(const char* path);
bool remove(const char* path);
bool mkdir(const char* path);
bool rmdir(const char* path);
bool rename(const char* from, const char* to);
inline bool exists(const std::string& p) { return exists(p.c_str()); }
inline bool remove(const std::string& p) { return remove(p.c_str()); }
inline bool mkdir(const std::string& p) { return mkdir(p.c_str()); }
// The folder, made if it's missing (one level): true if it's there after.
inline bool ensureFolder(const std::string& p) { return exists(p) || mkdir(p); }
inline bool rmdir(const std::string& p) { return rmdir(p.c_str()); }
inline bool rename(const std::string& a, const std::string& b) { return rename(a.c_str(), b.c_str()); }

// A folder's entries, at most `limit` of them; `each` stops the walk early by returning false. Every folder read
// on the card goes through here with a limit of its own (architecture review #8: 14 loops, five without one,
// and a folder of thousands of files held the storage task for seconds). Each entry is closed after `each`.
struct Walk {
    bool opened = false;  // the folder was there, and a folder
    size_t seen = 0;      // entries given to `each`
    bool cut = false;     // the limit was reached with entries left
};
Walk forEachEntry(const std::string& folder, size_t limit, const std::function<bool(File& entry)>& each);

}  // namespace roro::card

namespace roro {
using card::File;  // the firmware's files are the card's
}  // namespace roro
