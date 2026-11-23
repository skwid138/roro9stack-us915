#include "platform/tcp.h"

#include <fcntl.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

namespace roro::net {

namespace {
void setTimeouts(int fd, uint32_t ms) {
    timeval tv = {static_cast<time_t>(ms / 1000), static_cast<suseconds_t>((ms % 1000) * 1000)};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
}
void setBlocking(int fd, bool blocking) {
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK);
}
}  // namespace

int TcpClient::open(const char* host, uint16_t port, uint32_t timeoutMs) {
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (!host || getaddrinfo(host, nullptr, &hints, &found) != 0 || !found) return -1;
    sockaddr_in to = *reinterpret_cast<sockaddr_in*>(found->ai_addr);
    freeaddrinfo(found);
    to.sin_port = htons(port);

    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return -1;
    setBlocking(fd, false);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof to) < 0 && errno != EINPROGRESS) {
        close(fd);
        return -1;
    }
    fd_set writable;
    FD_ZERO(&writable);
    FD_SET(fd, &writable);
    timeval tv = {static_cast<time_t>(timeoutMs / 1000), static_cast<suseconds_t>((timeoutMs % 1000) * 1000)};
    int error = 0;
    socklen_t len = sizeof error;
    if (select(fd + 1, nullptr, &writable, nullptr, &tv) <= 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) < 0 || error) {
        close(fd);
        return -1;
    }
    int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
    setTimeouts(fd, timeoutMs);
    return fd;
}

TcpClient::TcpClient(int acceptedFd) : fd_(acceptedFd) {
    if (fd_ < 0) return;
    setBlocking(fd_, true);
    setTimeouts(fd_, timeoutMs_);
}

TcpClient::TcpClient(TcpClient&& other) noexcept : fd_(other.fd_), timeoutMs_(other.timeoutMs_) { other.fd_ = -1; }

TcpClient& TcpClient::operator=(TcpClient&& other) noexcept {
    if (this != &other) {
        stop();
        fd_ = other.fd_;
        timeoutMs_ = other.timeoutMs_;
        other.fd_ = -1;
    }
    return *this;
}

TcpClient::~TcpClient() {
    if (fd_ >= 0) close(fd_);
}

bool TcpClient::connect(const char* host, uint16_t port, uint32_t timeoutMs) {
    stop();
    timeoutMs_ = timeoutMs;
    fd_ = open(host, port, timeoutMs);
    if (fd_ < 0) return false;
    setBlocking(fd_, true);  // as Arduino's: writes wait (up to the timeout); reads ask first
    return true;
}

size_t TcpClient::available() {
    if (fd_ < 0) return 0;
    int n = 0;
    return ioctl(fd_, FIONREAD, &n) == 0 && n > 0 ? static_cast<size_t>(n) : 0;
}

int TcpClient::read(uint8_t* buf, size_t len) {
    if (fd_ < 0 || len == 0) return -1;
    int n = recv(fd_, buf, len, MSG_DONTWAIT);
    if (n > 0) return n;
    if (n == 0 || (errno != EWOULDBLOCK && errno != EAGAIN)) stop();  // closed by the other end, or broken
    return -1;
}

int TcpClient::read() {
    uint8_t b;
    return read(&b, 1) == 1 ? b : -1;
}

size_t TcpClient::write(const uint8_t* data, size_t len) {
    size_t sent = 0;
    while (fd_ >= 0 && sent < len) {
        int n = send(fd_, data + sent, len - sent, 0);
        if (n <= 0) {
            if (errno == EINTR) continue;
            stop();
            break;
        }
        sent += n;
    }
    return sent;
}

bool TcpClient::connected() {
    if (fd_ < 0) return false;
    uint8_t b;
    int n = recv(fd_, &b, 1, MSG_DONTWAIT | MSG_PEEK);
    if (n > 0) return true;
    if (n == 0 || (errno != EWOULDBLOCK && errno != EAGAIN && errno != ENOENT)) {
        stop();
        return false;
    }
    return true;
}

void TcpClient::flush() {
    uint8_t buf[256];
    for (size_t n = available(); fd_ >= 0 && n > 0; n = available())
        if (recv(fd_, buf, std::min(n, sizeof buf), MSG_DONTWAIT) <= 0) break;
}

void TcpClient::stop() {
    if (fd_ < 0) return;
    close(fd_);
    fd_ = -1;
}

void TcpClient::setNoDelay(bool on) {
    int v = on;
    if (fd_ >= 0) setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &v, sizeof v);
}

std::string TcpClient::remoteIp() const {
    sockaddr_in a = {};
    socklen_t len = sizeof a;
    if (fd_ < 0 || getpeername(fd_, reinterpret_cast<sockaddr*>(&a), &len) != 0) return "";
    char text[16];
    return inet_ntoa_r(a.sin_addr, text, sizeof text) ? text : "";
}

bool TcpServer::begin() {
    if (fd_ >= 0) return true;
    fd_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd_ < 0) return false;
    int on = 1;
    setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    sockaddr_in at = {};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_ANY);
    at.sin_port = htons(port_);
    if (bind(fd_, reinterpret_cast<sockaddr*>(&at), sizeof at) < 0 || listen(fd_, 4) < 0) {
        end();
        return false;
    }
    setBlocking(fd_, false);
    return true;
}

void TcpServer::end() {
    if (fd_ < 0) return;
    close(fd_);
    fd_ = -1;
}

TcpClient TcpServer::accept() {
    if (fd_ < 0) return TcpClient();
    int fd = ::accept(fd_, nullptr, nullptr);
    return TcpClient(fd);
}

}  // namespace roro::net
