#ifdef RORO_DEBUG

#include "services/debug_console.h"

#include <WiFi.h>

#include <algorithm>
#include <esp_core_dump.h>
#include <esp_flash.h>

#include "platform/console.h"
#include "version.h"

namespace roro {

namespace {

constexpr uint32_t kAuthTimeoutMs = 10000;
constexpr size_t kMaxLine = 240;
constexpr size_t kMaxQueued = 8;

// Compares without stopping at the first difference, so timing says nothing about the token.
bool sameToken(const std::string& a, const char* b) {
    size_t n = strlen(b);
    uint8_t diff = a.size() != n;
    for (size_t i = 0; i < n; i++) diff |= (i < a.size() ? a[i] : 0) ^ b[i];
    return diff == 0;
}

// Reads one line (without its \r\n) within `timeoutMs`; false on a timeout, a drop or an overlong line.
bool readLine(NetworkClient& c, std::string& line, uint32_t timeoutMs) {
    line.clear();
    uint32_t since = millis();
    while (c.connected() && millis() - since < timeoutMs) {
        int ch = c.read();
        if (ch < 0) {
            delay(10);
            continue;
        }
        if (ch == '\n') {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            return true;
        }
        if (line.size() >= kMaxLine) return false;
        line += static_cast<char>(ch);
    }
    return false;
}

// The raw core dump partition contents, as esp-coredump reads them ("-t raw").
void sendCoreDump(NetworkClient& client) {
    size_t addr = 0, size = 0;
    if (esp_core_dump_image_check() != ESP_OK || esp_core_dump_image_get(&addr, &size) != ESP_OK) {
        client.print("coredump: none\n");
        return;
    }
    client.printf("coredump: data %u\n", (unsigned)size);
    uint8_t buf[1024];
    for (size_t off = 0; off < size;) {
        size_t n = std::min(sizeof buf, size - off);
        if (esp_flash_read(nullptr, buf, addr + off, n) != ESP_OK) break;  // the host sees a short file
        if (client.write(buf, n) != n) return;
        off += n;
    }
    client.print("coredump: end\n");
}

}  // namespace

DebugConsole::DebugConsole(WifiService& wifi) : wifi_(wifi), lock_(xSemaphoreCreateMutex()) {}

void DebugConsole::start() {
    console.captureEspLogs();
    if (!task_) xTaskCreate(taskEntry, "debug", 6144, this, 1, &task_);
}

bool DebugConsole::takeCommand(std::string& line) {
    xSemaphoreTake(lock_, portMAX_DELAY);
    bool any = !commands_.empty();
    if (any) {
        line = std::move(commands_.front());
        commands_.pop_front();
    }
    xSemaphoreGive(lock_);
    return any;
}

void DebugConsole::taskEntry(void* self) { static_cast<DebugConsole*>(self)->listen(); }

void DebugConsole::listen() {
    NetworkServer server(kPort);
    bool listening = false;
    for (;;) {
        bool up = wifi_.state() == WifiController::State::Connected;
        if (up && !listening) {
            server.begin();
            listening = true;
        } else if (!up && listening) {
            server.end();
            listening = false;
        }
        if (listening) {
            NetworkClient client = server.accept();
            if (client) {
                client.setNoDelay(true);
                if (authenticate(client)) serve(client);
                client.stop();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

bool DebugConsole::authenticate(NetworkClient& client) {
    std::string token;
    if (readLine(client, token, kAuthTimeoutMs) && sameToken(token, RORO_DEBUG_TOKEN)) return true;
    console.printf("debug: refused a client from %s\n", client.remoteIP().toString().c_str());
    delay(1000);  // no quick retries
    client.print("denied\n");
    return false;
}

void DebugConsole::serve(NetworkClient& client) {
    console.printf("debug: client %s connected\n", client.remoteIP().toString().c_str());
    client.printf("%s %s debug console. 'help' lists the commands. Backlog follows.\n", kProductName, versionString());
    connected_ = true;
    uint32_t pos = console.oldest();
    uint8_t buf[512];
    std::string line;
    while (client.connected()) {
        // Console output since last time, including the replies to this client's commands.
        uint32_t skipped = 0;
        size_t n;
        while ((n = console.readSince(pos, buf, sizeof buf, skipped)) > 0) {
            if (skipped) client.printf("\n[... %u bytes lost: the console ran faster than the network]\n", (unsigned)skipped);
            if (client.write(buf, n) != n) break;
        }
        // Commands, one line at a time.
        while (client.available()) {
            int ch = client.read();
            if (ch == '\r') continue;
            if (ch != '\n') {
                if (line.size() < kMaxLine) line += static_cast<char>(ch);
                continue;
            }
            if (line == "quit" || line == "exit") {
                client.stop();
                break;
            }
            if (line == "reset") {  // answered here: works even when the main loop is stuck
                client.print("debug: restarting now\n");
                client.flush();
                delay(200);
                esp_restart();
            }
            if (line == "coredump get") {  // binary: answered here, not by the main loop
                sendCoreDump(client);
                line.clear();
                continue;
            }
            xSemaphoreTake(lock_, portMAX_DELAY);
            bool full = commands_.size() >= kMaxQueued;
            if (!full && !line.empty()) commands_.push_back(line);
            xSemaphoreGive(lock_);
            if (full) client.print("debug: busy, command dropped\n");
            line.clear();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    connected_ = false;
    console.println("debug: client disconnected");
}

}  // namespace roro

#endif
