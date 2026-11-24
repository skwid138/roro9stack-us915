#pragma once

#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <memory>
#include <string>

#include "platform/tcp.h"

namespace roro::net {

// TLS on mbedTLS over a TcpClient's socket, in the steps Arduino's NetworkClientSecure took (the memory
// figures of ADR 0006 were measured with them): the socket left non-blocking, the handshake polled,
// the CA chain freed once it is done. mbedTLS's state is allocated by connect() and freed by stop().
class TlsClient : public TcpClient {
   public:
    static constexpr uint32_t kDefaultTimeoutMs = 30000;     // Arduino's: connecting, then each read and write
    static constexpr uint32_t kHandshakeTimeoutMs = 120000;  // Arduino's

    TlsClient() = default;
    ~TlsClient() override;

    // How the server's certificate is checked: against these roots (PEM, kept by the caller), against
    // ESP-IDF's bundle, or not at all (the caller then pins it: fingerprintSha256()).
    void setCaCert(const char* pem) { caPem_ = pem, bundle_ = false, insecure_ = false; }
    void useCaBundle() { caPem_ = nullptr, bundle_ = true, insecure_ = false; }
    void setInsecure() { caPem_ = nullptr, bundle_ = false, insecure_ = true; }
    // Asks the server for records of 4 KB at most (TLS's maximum fragment length, RFC 6066), before
    // connect(). One that agrees costs a 4 KB receive buffer, not 16.7 KB; one that doesn't sends full
    // records all the same (about 3 in 4 Gemini servers, issue #176). It splits its handshake into 4 KB
    // records too: ESP-IDF's buffers take that only with the fixes of idf/patches/esp-idf.
    void askForSmallRecords() { smallRecords_ = true; }

    bool connect(const char* host, uint16_t port, uint32_t timeoutMs = kDefaultTimeoutMs) override;
    size_t available() override;
    int read(uint8_t* buf, size_t len) override;
    using TcpClient::read;
    size_t write(const uint8_t* data, size_t len) override;
    using Out::write;
    bool connected() override;
    void stop() override;

    // The last error, as mbedTLS words it; its code (0: none).
    int lastError(char* text, size_t size) const;
    // Before connect(): keep the chain the server showed, for peerCertificate(). mbedTLS 4 (ESP-IDF 6) keeps
    // none once the handshake is done, so it is copied while it is checked; only the `tls` command asks.
    void keepCertificates() { keepChain_ = true; }
    // The server's certificate, its chain after it (`next`), while connected; null unless keepCertificates().
    const mbedtls_x509_crt* peerCertificate() const;
    // The SHA-256 of the server's certificate, taken during the handshake (every connection).
    bool fingerprintSha256(uint8_t out[32]) const;

   private:
    struct State {
        mbedtls_net_context net;
        mbedtls_ssl_context ssl;
        mbedtls_ssl_config config;
        mbedtls_x509_crt ca;
        bool keepChain = false;
        bool haveLeaf = false;
        uint8_t leafSha256[32];
        std::string chainDer;           // each certificate's DER, its length first (4 bytes), if kept
        mbedtls_x509_crt chain;         // chainDer parsed, when peerCertificate() is first asked
        bool chainParsed = false;
    };
    static int onVerify(void* state, mbedtls_x509_crt* crt, int depth, uint32_t* flags);
    int fail(int err);
    std::unique_ptr<State> state_;
    const char* caPem_ = nullptr;
    bool bundle_ = false;
    bool insecure_ = false;
    int lastError_ = 0;
    bool smallRecords_ = false;
    bool keepChain_ = false;
};

}  // namespace roro::net
