#include "platform/card.h"

#include <sd_protocol_defs.h>  // SD_OCR_SDHC_CAP: no longer through sdmmc_cmd.h in ESP-IDF 6
#include <dirent.h>
#include <driver/sdspi_host.h>
#include <esp_vfs_fat.h>
#include <ff.h>
#include <sdmmc_cmd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

#include "diskio_impl.h"
#include "diskio_sdmmc.h"
#include "platform/spi_bus.h"

namespace roro::card {

namespace {

constexpr const char* kMount = "/sd";
sdmmc_card_t* card_ = nullptr;
Faults faults_;

std::string full(const char* path) {
    std::string p = kMount;
    if (!path || !*path || path[0] != '/') p += '/';
    if (path) p += path;
    while (p.size() > std::strlen(kMount) + 1 && p.back() == '/') p.pop_back();
    return p;
}

sdmmc_host_t host(uint32_t hz) {
    sdmmc_host_t h = SDSPI_HOST_DEFAULT();
    h.slot = spi::kHost;
    h.max_freq_khz = static_cast<int>(hz / 1000);
    return h;
}

sdspi_device_config_t device(int csPin) {
    sdspi_device_config_t d = SDSPI_DEVICE_CONFIG_DEFAULT();
    d.host_id = spi::kHost;
    d.gpio_cs = static_cast<gpio_num_t>(csPin);
    return d;
}

// CRC7 over the CID's first 15 bytes, as the card computes it (SD spec, 4.5).
uint8_t crc7(const uint8_t* data, size_t len) {
    uint8_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t byte = data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc <<= 1;
            if ((byte ^ crc) & 0x80) crc ^= 0x09;
            byte <<= 1;
        }
    }
    return crc & 0x7F;
}

}  // namespace

bool mount(int csPin, uint32_t hz) {
    if (card_) return true;
    if (!spi::begin()) return false;
    sdmmc_host_t h = host(hz);
    sdspi_device_config_t d = device(csPin);
    esp_vfs_fat_mount_config_t config = {};
    config.format_if_mount_failed = false;
    config.max_files = 5;  // as SD.begin() was given
    config.allocation_unit_size = 0;
    return esp_vfs_fat_sdspi_mount(kMount, &h, &d, &config, &card_) == ESP_OK;
}

void unmount() {
    if (!card_) return;
    esp_vfs_fat_sdcard_unmount(kMount, card_);
    card_ = nullptr;
}

bool mounted() { return card_ != nullptr; }

bool format(int csPin, uint32_t hz) {
    if (card_ || !spi::begin()) return false;
    sdmmc_host_t h = host(hz);
    sdspi_device_config_t d = device(csPin);
    sdspi_host_init();  // what mounting calls first; the bus itself is spi::begin()'s
    sdspi_dev_handle_t handle;
    if (sdspi_host_init_device(&d, &handle) != ESP_OK) return false;
    h.slot = handle;
    sdmmc_card_t c;
    bool ok = false;
    BYTE pdrv = 0xFF;
    if (sdmmc_card_init(&h, &c) == ESP_OK && ff_diskio_get_drive(&pdrv) == ESP_OK && pdrv != 0xFF) {
        ff_diskio_register_sdmmc(pdrv, &c);
        constexpr size_t kWork = 4096;  // FF_MAX_SS
        auto* work = static_cast<uint8_t*>(malloc(kWork));
        char drive[3] = {static_cast<char>('0' + pdrv), ':', 0};
        LBA_t partitions[] = {100, 0};  // one partition, the whole card
        MKFS_PARM options = {FM_FAT32, 0, 0, 0, 0};
        ok = work && f_fdisk(pdrv, partitions, work) == FR_OK && f_mkfs(drive, &options, work, kWork) == FR_OK;
        free(work);
        ff_diskio_unregister(pdrv);
    }
    sdspi_host_remove_device(handle);
    return ok;
}

uint64_t totalBytes() {
    uint64_t total = 0, free = 0;
    return card_ && esp_vfs_fat_info(kMount, &total, &free) == ESP_OK ? total : 0;
}

uint64_t usedBytes() {
    uint64_t total = 0, free = 0;
    return card_ && esp_vfs_fat_info(kMount, &total, &free) == ESP_OK ? total - free : 0;
}

uint64_t cardBytes() { return card_ ? static_cast<uint64_t>(card_->csd.capacity) * card_->csd.sector_size : 0; }

int drive() {
    if (!card_) return -1;
    BYTE pdrv = ff_diskio_get_pdrv_card(card_);
    return pdrv == 0xFF ? -1 : pdrv;
}

bool isSdhc() { return card_ && (card_->ocr & SD_OCR_SDHC_CAP); }

bool cid(uint8_t out[16]) {
    if (!card_ || card_->is_mmc) return false;
    const sdmmc_cid_t& c = card_->cid;  // each field as the card holds it (sdmmc_decode_cid)
    out[0] = c.mfg_id;
    out[1] = c.oem_id >> 8;
    out[2] = c.oem_id;
    for (int i = 0; i < 5; i++) out[3 + i] = c.name[i];
    out[8] = c.revision;
    out[9] = static_cast<uint32_t>(c.serial) >> 24;
    out[10] = static_cast<uint32_t>(c.serial) >> 16;
    out[11] = static_cast<uint32_t>(c.serial) >> 8;
    out[12] = static_cast<uint32_t>(c.serial);
    out[13] = (c.date >> 8) & 0x0F;  // 4 reserved bits, then the date's 12
    out[14] = c.date & 0xFF;
    out[15] = static_cast<uint8_t>(crc7(out, 15) << 1 | 1);
    return true;
}

Faults faults() { return faults_; }

// ---- File -------------------------------------------------------------------------------------------

struct File::Impl {
    std::string path;  // the card's
    std::string name;
    bool dir = false;
    FILE* file = nullptr;
    DIR* folder = nullptr;
    ~Impl() { closeAll(); }
    void closeAll() {
        if (file) fclose(file);
        if (folder) closedir(folder);
        file = nullptr;
        folder = nullptr;
    }
};

namespace {
std::string lastPart(const std::string& path) {
    if (path == "/" || path.empty()) return "/";
    size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
}  // namespace

File::operator bool() const { return impl_ && (impl_->file || impl_->folder); }
bool File::isDirectory() const { return impl_ && impl_->dir; }
const char* File::name() const { return impl_ ? impl_->name.c_str() : ""; }
const char* File::path() const { return impl_ ? impl_->path.c_str() : ""; }

size_t File::size() {
    if (!impl_ || !impl_->file) return 0;
    struct stat st;
    fflush(impl_->file);
    return fstat(fileno(impl_->file), &st) == 0 ? static_cast<size_t>(st.st_size) : 0;
}

time_t File::getLastWrite() {
    if (!impl_) return 0;
    struct stat st;
    return stat(full(impl_->path.c_str()).c_str(), &st) == 0 ? st.st_mtime : 0;
}

size_t File::position() {
    if (!impl_ || !impl_->file) return 0;
    long p = ftell(impl_->file);
    return p < 0 ? 0 : static_cast<size_t>(p);
}

bool File::seek(size_t pos) { return impl_ && impl_->file && fseek(impl_->file, static_cast<long>(pos), SEEK_SET) == 0; }

size_t File::available() {
    if (!impl_ || !impl_->file) return 0;
    size_t s = size(), p = position();
    return s > p ? s - p : 0;
}

int File::read() {
    if (!impl_ || !impl_->file) return -1;
    int c = fgetc(impl_->file);
    return c == EOF ? -1 : c;
}

size_t File::read(uint8_t* buf, size_t len) {
    if (!impl_ || !impl_->file) return 0;
    return fread(buf, 1, len, impl_->file);
}

std::string File::readStringUntil(char end) {
    std::string s;
    for (int c; (c = read()) >= 0 && c != end;) s += static_cast<char>(c);
    return s;
}

size_t File::readBytesUntil(char end, char* buf, size_t len) {
    size_t n = 0;
    for (int c; n < len && (c = read()) >= 0 && c != end;) buf[n++] = static_cast<char>(c);
    return n;
}

size_t File::write(const uint8_t* data, size_t len) {
    if (!impl_ || !impl_->file) return 0;
    return fwrite(data, 1, len, impl_->file);
}

void File::flush() {
    if (impl_ && impl_->file) fflush(impl_->file);
}

void File::close() {
    if (impl_) impl_->closeAll();
    impl_.reset();
}

File File::openNextFile() {
    if (!impl_ || !impl_->folder) return File();
    for (struct dirent* e; (e = readdir(impl_->folder));) {
        if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, "..")) continue;
        std::string child = impl_->path == "/" ? "/" + std::string(e->d_name) : impl_->path + "/" + e->d_name;
        return open(child.c_str(), "r");
    }
    return File();
}

Walk forEachEntry(const std::string& folder, size_t limit, const std::function<bool(File& entry)>& each) {
    Walk w;
    File dir = open(folder.c_str());
    if (!dir || !dir.isDirectory()) return w;
    w.opened = true;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
        if (w.seen >= limit) {
            w.cut = true;
            f.close();
            break;
        }
        w.seen++;
        bool more = each(f);
        f.close();
        if (!more) break;
    }
    dir.close();
    return w;
}

File open(const char* path, const char* mode, bool createFolders) {
    if (!card_ || !path) return File();
    auto impl = std::make_shared<File::Impl>();
    impl->path = path;
    impl->name = lastPart(impl->path);
    std::string p = full(path);
    if (createFolders && mode[0] != 'r') {
        for (size_t i = std::strlen(kMount) + 1; (i = p.find('/', i)) != std::string::npos; i++) {
            std::string folder = p.substr(0, i);
            ::mkdir(folder.c_str(), 0777);
        }
    }
    struct stat st;
    bool root = impl->path.find_first_not_of('/') == std::string::npos;  // FatFs can't stat a volume's root
    if (mode[0] == 'r' && (root || (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)))) {
        impl->dir = true;
        impl->folder = opendir(p.c_str());
        if (!impl->folder) return File();
    } else {
        impl->file = fopen(p.c_str(), mode);
        if (!impl->file) return File();
    }
    return File(impl);
}

bool exists(const char* path) {
    if (std::string(path ? path : "").find_first_not_of('/') == std::string::npos) return card_ != nullptr;
    struct stat st;
    return card_ && stat(full(path).c_str(), &st) == 0;
}

bool remove(const char* path) { return card_ && unlink(full(path).c_str()) == 0; }
bool mkdir(const char* path) { return card_ && ::mkdir(full(path).c_str(), 0777) == 0; }
bool rmdir(const char* path) { return card_ && ::rmdir(full(path).c_str()) == 0; }
bool rename(const char* from, const char* to) { return card_ && ::rename(full(from).c_str(), full(to).c_str()) == 0; }

}  // namespace roro::card

// Counts the driver's failed writes (linked with --wrap=sdmmc_write_sectors, idf/main/CMakeLists.txt).
extern "C" esp_err_t __real_sdmmc_write_sectors(sdmmc_card_t* card, const void* src, size_t start, size_t count);
extern "C" esp_err_t __wrap_sdmmc_write_sectors(sdmmc_card_t* card, const void* src, size_t start, size_t count) {
    esp_err_t err = __real_sdmmc_write_sectors(card, src, start, count);
    if (err != ESP_OK) {
        roro::card::faults_.count++;
        roro::card::faults_.lastError = err;
    }
    return err;
}
