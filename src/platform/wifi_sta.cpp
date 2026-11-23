#include "platform/wifi_sta.h"

#include <esp_event.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <lwip/ip4_addr.h>

#include <atomic>
#include <cstring>

namespace roro::wifi {

namespace {

esp_netif_t* netif_ = nullptr;
bool on_ = false;
std::atomic<Status> status_{Status::Off};
std::atomic<bool> scanning_{false}, scanned_{false};

void onEvent(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        auto* e = static_cast<wifi_event_sta_disconnected_t*>(data);
        Status was = status_;
        if (was == Status::Off) return;
        // While joining, Arduino told these apart as WL_NO_SSID_AVAIL and WL_CONNECT_FAILED.
        switch (e->reason) {
            case WIFI_REASON_NO_AP_FOUND:
            case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
            case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
            case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
                status_ = Status::NoNetwork;
                break;
            case WIFI_REASON_AUTH_FAIL:
            case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
            case WIFI_REASON_HANDSHAKE_TIMEOUT:
            case WIFI_REASON_ASSOC_FAIL:
            case WIFI_REASON_CONNECTION_FAIL:
                status_ = Status::Refused;
                break;
            default:
                status_ = Status::Disconnected;
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        scanning_ = false;
        scanned_ = true;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        status_ = Status::Connected;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        if (status_ == Status::Connected) status_ = Status::Disconnected;
    }
}

bool initOnce() {
    static bool done = false;
    if (done) return true;
    esp_err_t e = esp_netif_init();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return false;
    e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return false;
    netif_ = esp_netif_create_default_wifi_sta();
    if (!netif_) return false;
    esp_netif_set_hostname(netif_, "roro9stack");
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr);
    esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr);
    done = true;
    return true;
}

uint32_t ipField(int which) {
    esp_netif_ip_info_t info = {};
    if (!netif_ || esp_netif_get_ip_info(netif_, &info) != ESP_OK) return 0;
    return which == 0 ? info.ip.addr : which == 1 ? info.netmask.addr : info.gw.addr;
}

}  // namespace

bool powerOn() {
    if (on_) return true;
    if (!initOnce()) return false;
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&config) != ESP_OK) return false;
    esp_wifi_set_storage(WIFI_STORAGE_RAM);  // the Saved Networks are ours: nothing for ESP-IDF to keep in NVS
    esp_wifi_set_mode(WIFI_MODE_STA);
    if (esp_wifi_start() != ESP_OK) {
        esp_wifi_deinit();
        return false;
    }
    on_ = true;
    status_ = Status::Disconnected;
    return true;
}

void powerOff() {
    if (!on_) return;
    status_ = Status::Off;
    esp_wifi_disconnect();
    esp_wifi_stop();
    esp_wifi_deinit();
    on_ = false;
    scanning_ = scanned_ = false;
}

bool poweredOn() { return on_; }

void connect(const std::string& ssid, const std::string& password, const FixedIp* fixed) {
    if (!on_) return;
    esp_wifi_disconnect();
    if (fixed) {
        esp_netif_dhcpc_stop(netif_);
        esp_netif_ip_info_t info = {};
        info.ip.addr = fixed->address;
        info.gw.addr = fixed->gateway;
        info.netmask.addr = fixed->mask;
        esp_netif_set_ip_info(netif_, &info);
        setDns(fixed->dns1, fixed->dns2);
    } else {
        esp_netif_dhcpc_start(netif_);  // ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED is fine
    }
    wifi_config_t config = {};
    std::strncpy(reinterpret_cast<char*>(config.sta.ssid), ssid.c_str(), sizeof config.sta.ssid);
    std::strncpy(reinterpret_cast<char*>(config.sta.password), password.c_str(), sizeof config.sta.password);
    // As Arduino joined: at least WPA2 when there is a password, protected management frames if offered.
    config.sta.threshold.authmode = password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    config.sta.pmf_cfg.capable = true;
    config.sta.scan_method = WIFI_FAST_SCAN;
    esp_wifi_set_config(WIFI_IF_STA, &config);
    status_ = Status::Connecting;
    esp_wifi_connect();
}

void disconnect() {
    if (!on_) return;
    esp_wifi_disconnect();
    status_ = Status::Disconnected;
}

Status status() { return status_; }

uint32_t address() { return ipField(0); }
uint32_t mask() { return ipField(1); }
uint32_t gateway() { return ipField(2); }

uint32_t dns(int i) {
    esp_netif_dns_info_t d = {};
    if (!netif_ || esp_netif_get_dns_info(netif_, i == 0 ? ESP_NETIF_DNS_MAIN : ESP_NETIF_DNS_BACKUP, &d) != ESP_OK) return 0;
    return d.ip.u_addr.ip4.addr;
}

void setDns(uint32_t dns1, uint32_t dns2) {
    if (!netif_) return;
    esp_netif_dns_info_t d = {};
    d.ip.type = ESP_IPADDR_TYPE_V4;
    d.ip.u_addr.ip4.addr = dns1;
    esp_netif_set_dns_info(netif_, ESP_NETIF_DNS_MAIN, &d);
    d.ip.u_addr.ip4.addr = dns2;
    esp_netif_set_dns_info(netif_, ESP_NETIF_DNS_BACKUP, &d);
}

int rssi() {
    wifi_ap_record_t ap = {};
    return on_ && esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

std::string ssid() {
    wifi_ap_record_t ap = {};
    if (!on_ || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return "";
    return std::string(reinterpret_cast<const char*>(ap.ssid));
}

std::string text(uint32_t address) {
    char s[16];
    esp_ip4_addr_t a = {address};
    snprintf(s, sizeof s, IPSTR, IP2STR(&a));
    return s;
}

bool startScan(int channel, uint32_t msPerChannel) {
    if (!on_ || scanning_) return false;
    wifi_scan_config_t config = {};
    config.channel = static_cast<uint8_t>(channel);
    config.show_hidden = true;
    config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    config.scan_time.active.min = 100;  // as Arduino's scanNetworks()
    config.scan_time.active.max = msPerChannel;
    scanned_ = false;
    if (esp_wifi_scan_start(&config, false) != ESP_OK) return false;
    scanning_ = true;
    return true;
}

bool scanDone() { return scanned_; }

std::vector<ScanEntry> scanResults() {
    std::vector<ScanEntry> out;
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    std::vector<wifi_ap_record_t> records(n);
    if (n && esp_wifi_scan_get_ap_records(&n, records.data()) == ESP_OK) {
        records.resize(n);
        for (const auto& r : records) {
            char bssid[18];
            snprintf(bssid, sizeof bssid, "%02X:%02X:%02X:%02X:%02X:%02X", r.bssid[0], r.bssid[1], r.bssid[2], r.bssid[3], r.bssid[4], r.bssid[5]);
            out.push_back({reinterpret_cast<const char*>(r.ssid), bssid, r.primary, r.rssi, r.authmode});
        }
    } else {
        esp_wifi_clear_ap_list();
    }
    scanned_ = false;
    return out;
}

}  // namespace roro::wifi
