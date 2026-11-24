#include "platform/tls.h"

#include <esp_crt_bundle.h>
#include <mbedtls/error.h>
#include <mbedtls/sha256.h>

#include <cstring>

#include "platform/clock.h"

namespace roro::net {

TlsClient::~TlsClient() { stop(); }

int TlsClient::fail(int err) {
    lastError_ = err;
    stop();
    return err;
}

bool TlsClient::connect(const char* host, uint16_t port, uint32_t timeoutMs) {
    stop();
    lastError_ = 0;
    if (!caPem_ && !bundle_ && !insecure_) return false;  // as Arduino: no way to check, no connection
    timeoutMs_ = timeoutMs;
    fd_ = open(host, port, timeoutMs);  // non-blocking, as Arduino's ssl_client leaves it
    if (fd_ < 0) {
        lastError_ = MBEDTLS_ERR_NET_CONNECT_FAILED;
        return false;
    }

    state_.reset(new (std::nothrow) State());
    if (!state_) return fail(MBEDTLS_ERR_SSL_ALLOC_FAILED), false;
    State& s = *state_;
    mbedtls_ssl_init(&s.ssl);
    mbedtls_ssl_config_init(&s.config);
    mbedtls_ctr_drbg_init(&s.drbg);
    mbedtls_entropy_init(&s.entropy);
    mbedtls_x509_crt_init(&s.ca);
    s.net.fd = fd_;

    static const char kPersonal[] = "esp32-tls";  // Arduino's
    int ret = mbedtls_ctr_drbg_seed(&s.drbg, mbedtls_entropy_func, &s.entropy, reinterpret_cast<const unsigned char*>(kPersonal), sizeof kPersonal - 1);
    if (ret) return fail(ret), false;
    ret = mbedtls_ssl_config_defaults(&s.config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret) return fail(ret), false;
    if (insecure_) {
        mbedtls_ssl_conf_authmode(&s.config, MBEDTLS_SSL_VERIFY_NONE);
    } else if (caPem_) {
        mbedtls_ssl_conf_authmode(&s.config, MBEDTLS_SSL_VERIFY_REQUIRED);
        ret = mbedtls_x509_crt_parse(&s.ca, reinterpret_cast<const unsigned char*>(caPem_), std::strlen(caPem_) + 1);
        if (ret < 0) return fail(ret), false;
        mbedtls_ssl_conf_ca_chain(&s.config, &s.ca, nullptr);
    } else {
        mbedtls_ssl_conf_authmode(&s.config, MBEDTLS_SSL_VERIFY_REQUIRED);
        ret = esp_crt_bundle_attach(&s.config);
        if (ret < 0) return fail(ret), false;
    }
    if ((ret = mbedtls_ssl_set_hostname(&s.ssl, host))) return fail(ret), false;
    mbedtls_ssl_conf_rng(&s.config, mbedtls_ctr_drbg_random, &s.drbg);
    if (smallRecords_ && (ret = mbedtls_ssl_conf_max_frag_len(&s.config, MBEDTLS_SSL_MAX_FRAG_LEN_4096))) return fail(ret), false;
    if ((ret = mbedtls_ssl_setup(&s.ssl, &s.config))) return fail(ret), false;
    mbedtls_ssl_set_bio(&s.ssl, &s.net, mbedtls_net_send, mbedtls_net_recv, nullptr);

    uint32_t start = nowMs();
    while ((ret = mbedtls_ssl_handshake(&s.ssl)) != 0) {
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) return fail(ret), false;
        if (nowMs() - start > kHandshakeTimeoutMs) return fail(MBEDTLS_ERR_SSL_TIMEOUT), false;
        delayMs(2);
    }
    if (!insecure_ && mbedtls_ssl_get_verify_result(&s.ssl) != 0) return fail(MBEDTLS_ERR_X509_CERT_VERIFY_FAILED), false;
    if (s.ca.version) mbedtls_x509_crt_free(&s.ca);  // as Arduino: the roots aren't needed once connected
    return true;
}

size_t TlsClient::available() {
    if (!state_) return 0;
    int ret = mbedtls_ssl_read(&state_->ssl, nullptr, 0);  // takes in a record that has arrived, if one has
    size_t n = mbedtls_ssl_get_bytes_avail(&state_->ssl);
    if (ret < 0 && ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
        fail(ret);
        return 0;
    }
    return n;
}

int TlsClient::read(uint8_t* buf, size_t len) {
    if (!state_ || len == 0) return -1;
    if (available() == 0) return -1;
    int ret = mbedtls_ssl_read(&state_->ssl, buf, len);
    if (ret > 0) return ret;
    if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) fail(ret);
    return -1;
}

size_t TlsClient::write(const uint8_t* data, size_t len) {
    if (!state_) return 0;
    constexpr size_t kChunk = 4096;  // Arduino's; also our largest outgoing record (ADR 0006)
    size_t sent = 0;
    uint32_t progress = nowMs();
    while (state_ && sent < len) {
        int ret = mbedtls_ssl_write(&state_->ssl, data + sent, std::min(len - sent, kChunk));
        if (ret > 0) {
            sent += ret;
            progress = nowMs();
            continue;
        }
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
            fail(ret);
            break;
        }
        if (nowMs() - progress > timeoutMs_) {
            fail(MBEDTLS_ERR_SSL_TIMEOUT);
            break;
        }
        delayMs(2);
    }
    return sent;
}

bool TlsClient::connected() {
    available();  // as Arduino's: a read of nothing finds a closed or broken connection
    return state_ != nullptr;
}

void TlsClient::stop() {
    if (state_) {
        State& s = *state_;
        mbedtls_x509_crt_free(&s.ca);
        mbedtls_ssl_free(&s.ssl);
        mbedtls_ssl_config_free(&s.config);
        mbedtls_ctr_drbg_free(&s.drbg);
        mbedtls_entropy_free(&s.entropy);
        state_.reset();
    }
    TcpClient::stop();
}

int TlsClient::lastError(char* text, size_t size) const {
    if (text && size) {
        text[0] = 0;
        if (lastError_) mbedtls_strerror(lastError_, text, size);
    }
    return lastError_;
}

const mbedtls_x509_crt* TlsClient::peerCertificate() const {
    return state_ ? mbedtls_ssl_get_peer_cert(&state_->ssl) : nullptr;
}

bool TlsClient::fingerprintSha256(uint8_t out[32]) const {
    const mbedtls_x509_crt* crt = peerCertificate();
    return crt && mbedtls_sha256(crt->raw.p, crt->raw.len, out, 0) == 0;
}

}  // namespace roro::net
