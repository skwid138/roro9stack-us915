#include "platform/tls.h"

#include <esp_crt_bundle.h>
#include <mbedtls/error.h>
#include <psa/crypto.h>

#include <cstring>

#include "platform/clock.h"

namespace roro::net {

TlsClient::~TlsClient() { stop(); }

// Every certificate of the chain passes here during the handshake, depth 0 (the server's own) last, with the
// rest of what the server sent after it in `next`. Nothing is decided here: the flags are left as they are.
int TlsClient::onVerify(void* state, mbedtls_x509_crt* crt, int depth, uint32_t* flags) {
    (void)flags;
    if (depth != 0) return 0;
    State& s = *static_cast<State*>(state);
    size_t n = 0;
    s.haveLeaf = psa_hash_compute(PSA_ALG_SHA_256, crt->raw.p, crt->raw.len, s.leafSha256, sizeof s.leafSha256, &n) == PSA_SUCCESS;
    if (s.keepChain) {
        s.chainDer.clear();
        for (const mbedtls_x509_crt* c = crt; c && c->raw.p; c = c->next) {
            uint32_t len = c->raw.len;
            s.chainDer.append(reinterpret_cast<const char*>(&len), sizeof len);
            s.chainDer.append(reinterpret_cast<const char*>(c->raw.p), len);
        }
    }
    return 0;
}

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
    mbedtls_x509_crt_init(&s.ca);
    mbedtls_x509_crt_init(&s.chain);
    s.net.fd = fd_;
    s.keepChain = keepChain_;

    // No random generator to set up: mbedTLS 4 takes PSA's, which ESP-IDF starts at boot.
    int ret = mbedtls_ssl_config_defaults(&s.config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret) return fail(ret), false;
    if (insecure_) {
        // OPTIONAL, not NONE: mbedTLS 4 calls no verify callback under NONE, and the fingerprint is taken there.
        // A certificate that doesn't check out doesn't stop the handshake, and the result isn't looked at.
        mbedtls_ssl_conf_authmode(&s.config, MBEDTLS_SSL_VERIFY_OPTIONAL);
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
    // The bundle sets its own verify callback, which this one would replace: its connections have no fingerprint
    // (nothing asks for one: IRC pins only without the bundle).
    if (!bundle_) mbedtls_ssl_conf_verify(&s.config, onVerify, &s);
    if ((ret = mbedtls_ssl_set_hostname(&s.ssl, host))) return fail(ret), false;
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
        mbedtls_x509_crt_free(&s.chain);
        mbedtls_ssl_free(&s.ssl);
        mbedtls_ssl_config_free(&s.config);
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
    if (!state_ || state_->chainDer.empty()) return nullptr;
    State& s = *state_;
    if (!s.chainParsed) {
        s.chainParsed = true;
        for (size_t at = 0; at + 4 <= s.chainDer.size();) {
            uint32_t len;
            std::memcpy(&len, s.chainDer.data() + at, sizeof len);
            at += sizeof len;
            if (len > s.chainDer.size() - at) break;
            if (mbedtls_x509_crt_parse_der(&s.chain, reinterpret_cast<const unsigned char*>(s.chainDer.data() + at), len) != 0) break;
            at += len;
        }
    }
    return s.chain.raw.p ? &s.chain : nullptr;
}

bool TlsClient::fingerprintSha256(uint8_t out[32]) const {
    if (!state_ || !state_->haveLeaf) return false;
    std::memcpy(out, state_->leafSha256, sizeof state_->leafSha256);
    return true;
}

}  // namespace roro::net
