#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>

#include "traffic.h"

namespace roro {

// A TcpClient (or TlsClient) that adds what it reads and writes to its service's traffic counters (S1,
// Q121). Only the two buffer calls are overridden: the single-byte ones, print() and printf() all go
// through them, so every byte is counted once.
template <class Base>
class Counted : public Base {
   public:
    explicit Counted(net::User user) : user_(user) {}
    Counted(Base&& accepted, net::User user) : Base(std::move(accepted)), user_(user) {}

    size_t write(const uint8_t* buf, size_t size) override {
        size_t n = Base::write(buf, size);
        net::sent(user_, n);
        return n;
    }
    using Base::write;

    int read(uint8_t* buf, size_t size) override {
        int n = Base::read(buf, size);
        if (n > 0) net::received(user_, static_cast<size_t>(n));
        return n;
    }
    using Base::read;

   private:
    net::User user_;
};

}  // namespace roro
