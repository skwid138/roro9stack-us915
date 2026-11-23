#include "services/web_share.h"


#include <esp_http_server.h>
#include <esp_random.h>

#include <memory>

#include "file_list.h"
#include "file_names.h"
#include "platform/console.h"
#include "services/web_share_page.h"
#include "platform/clock.h"
#include "platform/card.h"
#include "part_file.h"
#include "platform/sd_card_port.h"

namespace roro {

namespace {
constexpr size_t kPiece = 8192;   // read from or written to the card at once
constexpr size_t kMaxListed = 300;

WebShare& shareOf(httpd_req_t* req) { return *static_cast<WebShare*>(req->user_ctx); }

esp_err_t reply(httpd_req_t* req, const char* status, const std::string& text) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, text.c_str(), static_cast<ssize_t>(text.size()));
}

std::string queryOf(httpd_req_t* req) {
    size_t len = httpd_req_get_url_query_len(req);
    if (!len || len > 600) return "";
    std::string q(len + 1, '\0');
    if (httpd_req_get_url_query_str(req, &q[0], len + 1) != ESP_OK) return "";
    q.resize(len);
    return q;
}

// The request's path, checked; or an answer already sent and false.
bool pathOf(httpd_req_t* req, std::string& path) {
    std::string query = queryOf(req);
    if (!files::queryParam(query, "path", path)) return reply(req, "400 Bad Request", "No path"), false;
    std::string why = files::checkSharePath(path);
    if (!why.empty()) return reply(req, "400 Bad Request", why), false;
    return true;
}

// Has this browser typed the code? If not: 401, and false.
bool allowed(httpd_req_t* req) {
    char cookie[160] = "";
    httpd_req_get_hdr_value_str(req, "Cookie", cookie, sizeof cookie);
    if (shareOf(req).auth().allowed(files::cookieValue(cookie, "s"))) return true;
    reply(req, "401 Unauthorized", "The code, please");
    return false;
}

esp_err_t noCard(httpd_req_t* req) { return reply(req, "503 Service Unavailable", "No SD card"); }

esp_err_t page(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, kWebSharePage, sizeof kWebSharePage - 1);
}

esp_err_t login(httpd_req_t* req) {
    char body[64] = "";
    int n = httpd_req_recv(req, body, std::min<size_t>(req->content_len, sizeof body - 1));
    std::string code;
    files::queryParam(n > 0 ? std::string(body, static_cast<size_t>(n)) : "", "code", code);
    uint8_t random[16];
    esp_fill_random(random, sizeof random);
    std::string token;
    switch (shareOf(req).auth().login(code, nowMs(), random, token)) {
        case files::ShareAuth::Result::Ok: {
            std::string cookie = "s=" + token + "; HttpOnly; SameSite=Strict; Path=/";
            httpd_resp_set_hdr(req, "Set-Cookie", cookie.c_str());
            shareOf(req).note("a browser opened", "");
            return reply(req, "200 OK", "ok");
        }
        case files::ShareAuth::Result::Locked: return reply(req, "429 Too Many Requests", "Too many wrong codes: wait a minute");
        default: return reply(req, "403 Forbidden", "That isn't the code on the screen");
    }
}

esp_err_t list(httpd_req_t* req) {
    std::string path;
    if (!allowed(req) || !pathOf(req, path)) return ESP_OK;
    WebShare& share = shareOf(req);
    std::string json, why;
    bool ran = share.storage().runAndWait([&]() {
        File dir = card::open(path.c_str());
        if (!dir || !dir.isDirectory()) {
            why = "No such folder";
            return;
        }
        files::ShareListing listing(path);
        bool more = false;
        for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
            if (listing.count() >= kMaxListed) {
                more = true;
                f.close();
                break;
            }
            listing.add(f.name(), static_cast<uint32_t>(f.size()), f.isDirectory(), static_cast<int64_t>(f.getLastWrite()));
            f.close();
        }
        dir.close();
        json = listing.json(more);
    });
    if (!ran) return noCard(req);
    if (!why.empty()) return reply(req, "404 Not Found", why);
    share.note("listed", path);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json.c_str(), static_cast<ssize_t>(json.size()));
}

esp_err_t download(httpd_req_t* req) {
    std::string path;
    if (!allowed(req) || !pathOf(req, path)) return ESP_OK;
    WebShare& share = shareOf(req);
    auto file = std::make_shared<File>();
    std::unique_ptr<char[]> piece(new (std::nothrow) char[kPiece]);
    if (!piece) return reply(req, "503 Service Unavailable", "Not enough memory");
    bool found = false;
    if (!share.storage().runAndWait([&]() {
            *file = card::open(path.c_str(), "r");
            found = *file && !file->isDirectory();
            if (*file && !found) file->close();
        }))
        return noCard(req);
    if (!found) return reply(req, "404 Not Found", "No such file");
    share.note("sent", path);
    std::string disposition = "attachment; filename=" + files::jsonString(files::baseName(path));
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Content-Disposition", disposition.c_str());
    esp_err_t err = ESP_OK;
    for (;;) {
        int n = 0;
        if (!share.storage().runAndWait([&]() { n = file->read(reinterpret_cast<uint8_t*>(piece.get()), kPiece); })) {
            err = ESP_FAIL;
            break;
        }
        if (n <= 0) break;
        err = httpd_resp_send_chunk(req, piece.get(), n);
        if (err != ESP_OK) break;  // the browser went away
        share.counted(0, static_cast<uint32_t>(n));
    }
    share.storage().runJob([file]() { file->close(); });
    if (err == ESP_OK) return httpd_resp_send_chunk(req, nullptr, 0);
    return ESP_FAIL;  // closes the connection: the browser sees a download cut short, not a whole file
}

// The file arriving, on the card's side (lib/files' PartFile, as for every file put on the card). Used in
// storage jobs only: its file is opened and closed on the storage task.
struct Incoming {
    SdCardPort port;
    files::PartFile part;
    Incoming(const std::string& path, uint32_t size) : part(port, path, size) {}
};

// The file arrives as the request's body and goes to the card a piece at a time, under a
// temporary name: the real one only ever holds a whole file, read back first.
esp_err_t upload(httpd_req_t* req) {
    std::string path;
    if (!allowed(req) || !pathOf(req, path)) return ESP_OK;
    WebShare& share = shareOf(req);
    std::string replace;
    bool mayReplace = files::queryParam(queryOf(req), "replace", replace) && replace == "1";
    std::string name = files::baseName(path), why = name.empty() ? "No name" : files::checkName(name);
    if (!why.empty()) return reply(req, "400 Bad Request", why);
    size_t total = req->content_len;
    auto in = std::make_shared<Incoming>(path, static_cast<uint32_t>(total));
    std::string part = in->part.partPath();
    std::unique_ptr<char[]> piece(new (std::nothrow) char[kPiece]);
    if (!piece) return reply(req, "503 Service Unavailable", "Not enough memory");
    const char* status = nullptr;
    bool ran = share.storage().runAndWait([&]() {
        File parent = card::open(files::parentOf(path).c_str());
        bool folder = parent && parent.isDirectory();
        if (parent) parent.close();
        if (!folder) {
            status = "404 Not Found";
            why = "No such folder";
            return;
        }
        if (card::exists(path.c_str())) {
            File there = card::open(path.c_str());
            bool isFolder = there && there.isDirectory();
            if (there) there.close();
            std::string readOnly = isFolder ? "A folder has that name" : mayReplace ? share.ops().whyReadOnly(path, false) : "";
            if (!readOnly.empty()) {
                status = "403 Forbidden";
                why = readOnly;
                return;
            }
            if (!mayReplace) {
                status = "409 Conflict";
                why = "It is there already";
                return;
            }
        }
        std::string refused = in->part.begin();  // room for it, and an empty .part
        if (refused == "not enough space") {
            status = "507 Insufficient Storage";
            why = "Not enough room on the card";
        } else if (!refused.empty()) {
            status = "500 Internal Server Error";
            why = "The card refused to make the file";
        }
    });
    if (!ran) return noCard(req);
    if (status) return reply(req, status, why);
    share.note("receiving", path);
    size_t got = 0;
    int idle = 0;
    bool wrote = true;
    while (got < total && wrote) {
        int n = httpd_req_recv(req, piece.get(), std::min(kPiece, total - got));
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++idle < 3) continue;
        if (n <= 0) break;
        idle = 0;
        if (!share.storage().runAndWait([&]() { wrote = in->part.append(reinterpret_cast<const uint8_t*>(piece.get()), static_cast<size_t>(n)); })) wrote = false;
        got += static_cast<size_t>(n);
        share.counted(static_cast<uint32_t>(n), 0);
    }
    bool whole = wrote && got == total, placed = false, closed = true;
    size_t onCard = 0;
    // Read back a slice a wait: a whole large file at once would outlast the wait for the storage task.
    for (bool done = !whole; closed && !done;) closed = share.storage().runAndWait([&]() { done = in->part.checkSome(32 * 1024); });
    if (closed) closed = share.storage().runAndWait([&]() {
        if (whole) {
            whole = in->part.checkResult(nullptr).empty();
            onCard = in->part.readBack();
        }
        if (whole) placed = in->part.place().empty();
        in->part.abandon();  // the .part goes, unless it was checked whole (its rename failed: the file it replaces may be gone)
    });
    if (placed) {
        share.note("received", path);
        return reply(req, "200 OK", "ok");
    }
    // Not run: nothing was closed, measured or renamed. The card's task closes it and removes the
    // .part when it can: a File is never closed on this task.
    if (!closed) {
        share.storage().runJob([in]() { in->part.abandon(); });
        if (got < total) return ESP_FAIL;
        return reply(req, "503 Service Unavailable", "The card isn't answering");
    }
    if (got < total) return ESP_FAIL;  // the browser went away, or the network did
    if (whole) return reply(req, "500 Internal Server Error", "The card refused the new name: the file is kept as " + files::baseName(part));
    if (wrote) return reply(req, "500 Internal Server Error", "The card kept " + std::to_string(onCard) + " of " + std::to_string(got) + " bytes");
    return reply(req, "500 Internal Server Error", "The card refused a write");
}

esp_err_t remove(httpd_req_t* req) {
    std::string path;
    if (!allowed(req) || !pathOf(req, path)) return ESP_OK;
    WebShare& share = shareOf(req);
    if (path == "/") return reply(req, "403 Forbidden", "Not the card itself");
    std::string why;
    const char* status = "403 Forbidden";
    bool ran = share.storage().runAndWait([&]() {
        File f = card::open(path.c_str());
        if (!f) {
            status = "404 Not Found";
            why = "It isn't there";
            return;
        }
        bool folder = f.isDirectory();
        f.close();
        why = share.ops().whyReadOnly(path, folder);
        if (!why.empty()) return;
        if (folder ? !card::rmdir(path.c_str()) : !card::remove(path.c_str())) why = folder ? "That folder isn't empty: delete what is in it first" : "The card refused";
    });
    if (!ran) return noCard(req);
    if (!why.empty()) return reply(req, status, why);
    share.note("deleted", path);
    return reply(req, "200 OK", "ok");
}

esp_err_t makeFolder(httpd_req_t* req) {
    std::string path;
    if (!allowed(req) || !pathOf(req, path)) return ESP_OK;
    WebShare& share = shareOf(req);
    std::string why = files::checkName(files::baseName(path));
    if (!why.empty()) return reply(req, "400 Bad Request", why);
    bool ran = share.storage().runAndWait([&]() {
        if (card::exists(path.c_str())) why = "It is there already";
        else if (!card::mkdir(path.c_str())) why = "The card refused";
    });
    if (!ran) return noCard(req);
    if (!why.empty()) return reply(req, "409 Conflict", why);
    share.note("made", path);
    return reply(req, "200 OK", "ok");
}
}  // namespace

void WebShare::note(const char* what, const std::string& path) {
    requests_++;
    std::string text = path.empty() ? what : std::string(what) + " " + files::fitName(files::baseName(path).empty() ? "/" : files::baseName(path), 26);
    strlcpy(last_, text.c_str(), sizeof last_);
}

std::string WebShare::last() const { return last_; }

std::string WebShare::url() const {
    std::string ip = wifi_.ip();
    return ip.empty() ? "" : "http://" + ip + "/";
}

std::string WebShare::start() {
    if (server_) return "";
    if (wifi_.ip().empty()) return "Wi-Fi isn't connected";
    if (!storage_.state().present) return "No SD card";
    uint8_t random[4];
    esp_fill_random(random, sizeof random);
    auth_.begin(random);
    requests_ = bytesIn_ = bytesOut_ = 0;
    last_[0] = 0;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;  // a phone's browser opens more connections than it closes
    config.max_uri_handlers = 8;
    config.recv_wait_timeout = 10;
    config.send_wait_timeout = 10;
    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &config) != ESP_OK) return "The server couldn't start";
    const httpd_uri_t routes[] = {
        {"/", HTTP_GET, page, this},           {"/api/login", HTTP_POST, login, this},     {"/api/list", HTTP_GET, list, this},
        {"/dl", HTTP_GET, download, this},     {"/up", HTTP_PUT, upload, this},            {"/api/delete", HTTP_POST, remove, this},
        {"/api/mkdir", HTTP_POST, makeFolder, this},
    };
    for (const auto& r : routes) httpd_register_uri_handler(server, &r);
    server_ = server;
    console.printf("share: on at %s\n", url().c_str());
    return "";
}

void WebShare::stop() {
    if (!server_) return;
    httpd_stop(static_cast<httpd_handle_t>(server_));
    server_ = nullptr;
    uint8_t zero[4] = {0, 0, 0, 0};
    auth_.begin(zero);  // nobody is logged in any more
    console.println("share: off");
}

}  // namespace roro
