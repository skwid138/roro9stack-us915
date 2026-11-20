#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "platform/out.h"

namespace roro::net {

// A TCP connection on lwIP's sockets, with what the firmware used of Arduino's NetworkClient:
// connect with a timeout, available() and a read() that doesn't wait (-1 when nothing has come),
// write() that does (up to the timeout), connected(), stop(). TlsClient builds on it.
class TcpClient : public Out {
   public:
    static constexpr uint32_t kDefaultTimeoutMs = 3000;  // Arduino's WIFI_CLIENT_DEF_CONN_TIMEOUT_MS

    TcpClient() = default;
    explicit TcpClient(int acceptedFd);  // a connection a TcpServer accepted
    TcpClient(TcpClient&& other) noexcept;
    TcpClient& operator=(TcpClient&& other) noexcept;
    TcpClient(const TcpClient&) = delete;
    TcpClient& operator=(const TcpClient&) = delete;
    ~TcpClient() override;

    virtual bool connect(const char* host, uint16_t port, uint32_t timeoutMs = kDefaultTimeoutMs);
    virtual size_t available();
    virtual int read(uint8_t* buf, size_t len);  // -1 when nothing is there yet
    int read();
    size_t write(const uint8_t* data, size_t len) override;
    using Out::write;
    virtual bool connected();
    virtual void stop();
    // As Arduino's flush(): drops what has come in and not been read. Writes need nothing: they are
    // sent when write() returns.
    void flush();
    explicit operator bool() { return connected(); }

    void setNoDelay(bool on);
    std::string remoteIp() const;
    int fd() const { return fd_; }

   protected:
    // Resolves `host` and opens a TCP connection to it within `timeoutMs`, the socket left
    // non-blocking. -1 if it can't.
    static int open(const char* host, uint16_t port, uint32_t timeoutMs);
    int fd_ = -1;
    uint32_t timeoutMs_ = kDefaultTimeoutMs;
};

// Listens on a port; accept() doesn't wait.
class TcpServer {
   public:
    explicit TcpServer(uint16_t port) : port_(port) {}
    ~TcpServer() { end(); }
    bool begin();
    void end();
    TcpClient accept();  // empty (false) when no one is waiting
    bool listening() const { return fd_ >= 0; }

   private:
    uint16_t port_;
    int fd_ = -1;
};

}  // namespace roro::net
