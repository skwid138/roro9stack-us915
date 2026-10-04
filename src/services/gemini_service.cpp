#include "services/gemini_service.h"

#include <NetworkClientSecure.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <memory>

#include "platform/console.h"

namespace roro {

namespace {

struct ConsoleFetch {
    GeminiService* service;
    std::string url;
    volatile bool* busy;
};

std::string hex(const uint8_t* data, size_t len) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < len; i++) {
        out += digits[data[i] >> 4];
        out += digits[data[i] & 15];
    }
    return out;
}

}  // namespace

bool GeminiService::fetchToConsole(const std::string& url) {
    if (busy_) return false;
    busy_ = true;
    auto* job = new ConsoleFetch{this, url, &busy_};
    if (xTaskCreate(consoleTask, "gemini", 6144, job, 1, nullptr) != pdPASS) {
        delete job;
        busy_ = false;
        return false;
    }
    return true;
}

void GeminiService::consoleTask(void* arg) {
    std::unique_ptr<ConsoleFetch> job(static_cast<ConsoleFetch*>(arg));
    // Until step 2's URL parser: gemini://host[:port]/path
    std::string rest = job->url.substr(job->url.find("://") == std::string::npos ? 0 : job->url.find("://") + 3);
    std::string authority = rest.substr(0, rest.find('/'));
    std::string host = authority.substr(0, authority.find(':'));
    uint16_t port = authority.find(':') == std::string::npos ? 1965 : atoi(authority.substr(authority.find(':') + 1).c_str());

    size_t before = esp_get_free_heap_size(), lowest = before;
    auto track = [&lowest]() { lowest = std::min<size_t>(lowest, esp_get_free_heap_size()); };
    uint32_t start = millis();
    {
        NetworkClientSecure tls;
        tls.setInsecure();  // trust on first use: the fingerprint is what counts (Q71)
        tls.setTimeout(15);
        if (!tls.connect(host.c_str(), port)) {
            console.printf("gemini: cannot connect to %s:%u\n", host.c_str(), port);
        } else {
            uint32_t connected = millis();
            track();  // the handshake's buffers are allocated now
            uint8_t sha[32];
            std::string fingerprint = tls.getFingerprintSHA256(sha) ? hex(sha, 32) : "?";
            tls.print((job->url + "\r\n").c_str());
            std::string header, sample;
            size_t body = 0;
            bool inBody = false;
            uint32_t last = millis();
            while (tls.connected() || tls.available()) {
                int c = tls.read();
                if (c < 0) {
                    if (millis() - last > 15000) break;
                    delay(5);
                    continue;
                }
                last = millis();
                if ((body & 255) == 0) track();
                if (!inBody) {
                    if (c == '\n') inBody = true;
                    else if (c != '\r' && header.size() < 1100) header += static_cast<char>(c);
                } else {
                    body++;
                    if (sample.size() < 400) sample += static_cast<char>(c);
                }
            }
            console.printf("gemini: %s\ngemini: header '%s', %u bytes, TLS %lu ms, total %lu ms\n", job->url.c_str(),
                           header.c_str(), (unsigned)body, (unsigned long)(connected - start),
                           (unsigned long)(millis() - start));
            console.printf("gemini: certificate sha256 %s\n", fingerprint.c_str());
            console.printf("--- first bytes ---\n%s\n--- end ---\n", sample.c_str());
        }
        tls.stop();
    }
    console.printf("gemini: heap %u before, %u lowest during, %u after; stack left %u\n", (unsigned)before,
                   (unsigned)lowest, (unsigned)esp_get_free_heap_size(), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    *job->busy = false;
    job.reset();
    vTaskDelete(nullptr);
}

}  // namespace roro
