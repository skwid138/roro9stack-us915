#pragma once

#include <cstddef>
#include <cstdint>

#include "traffic.h"

namespace roro {

// A NetworkClient (or NetworkClientSecure) that adds what it reads and writes to its service's
// traffic counters (S1, Q121). Only the two buffer calls are overridden: the single-byte ones,
// print() and printf() all go through them, so every byte is counted once.
template <class Base>
class Counted : public Base {
   public:
    explicit Counted(net::User user) : user_(user) {}
    Counted(const Base& accepted, net::User user) : Base(accepted), user_(user) {}

    // Overriding the buffer calls hides the single-byte ones; these put them back. They end up in
    // the buffer calls below, where the counting happens.
    int read() override { return Base::read(); }
    size_t write(uint8_t byte) override { return Base::write(byte); }

    size_t write(const uint8_t* buf, size_t size) override {
        size_t n = Base::write(buf, size);
        net::sent(user_, n);
        return n;
    }

    int read(uint8_t* buf, size_t size) override {
        int n = Base::read(buf, size);
        if (n > 0) net::received(user_, static_cast<size_t>(n));
        return n;
    }

   private:
    net::User user_;
};

}  // namespace roro
