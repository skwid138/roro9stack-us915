#pragma once

#include <nvs.h>
#include <nvs_flash.h>

#include <string>

#include "key_value_store.h"

namespace roro {

// Settings persistence in the ESP32's internal flash (NVS), the "roro" namespace: what Arduino's
// Preferences did for it, on ESP-IDF's API (each write committed at once, as Preferences did).
class NvsStore : public KeyValueStore {
   public:
    void begin() {
        // What Arduino's start-up did: a partition that is full or from a newer format is erased.
        esp_err_t e = nvs_flash_init();
        if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
            nvs_flash_erase();
            nvs_flash_init();
        }
        if (nvs_open("roro", NVS_READWRITE, &handle_) != ESP_OK) handle_ = 0;
    }

    bool getInt(const char* key, int32_t& out) override {
        if (!isKey(key)) return false;
        if (nvs_get_i32(handle_, key, &out) != ESP_OK) out = 0;  // another type: Preferences gave 0
        return true;
    }
    bool getString(const char* key, std::string& out) override {
        if (!isKey(key)) return false;
        size_t len = 0;
        out.clear();
        if (nvs_get_str(handle_, key, nullptr, &len) == ESP_OK && len > 0) {
            out.resize(len);
            if (nvs_get_str(handle_, key, out.data(), &len) == ESP_OK) out.resize(len - 1);  // without the NUL
            else out.clear();
        }
        return true;
    }
    void putInt(const char* key, int32_t value) override {
        if (handle_ && nvs_set_i32(handle_, key, value) == ESP_OK) nvs_commit(handle_);
    }
    void putString(const char* key, const std::string& value) override {
        if (handle_ && nvs_set_str(handle_, key, value.c_str()) == ESP_OK) nvs_commit(handle_);
    }
    void remove(const char* key) override {
        if (handle_ && nvs_erase_key(handle_, key) == ESP_OK) nvs_commit(handle_);
    }

   private:
    bool isKey(const char* key) const {
        nvs_type_t type;
        return handle_ && nvs_find_key(handle_, key, &type) == ESP_OK;
    }
    nvs_handle_t handle_ = 0;
};

}  // namespace roro
