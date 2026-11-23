#pragma once

#include <cstdint>
#include <string>

#include "key_value_store.h"

namespace roro::release {

// What a Firmware Update leaves in flash (NVS), and what is read back from it, in one place (architecture
// review, finding #3): which version was installed and from which, whether by itself, how many times an image
// on Probation has started, which version failed here, and the daily check's day and find. The keys keep
// the names they always had, so an update reads what the firmware before it wrote.
class UpdateLedger {
   public:
    explicit UpdateLedger(KeyValueStore& store) : store_(store) {}

    // First thing at boot: one more start of an image on Probation. True when it must roll back now: it
    // started before and died before confirming (Probation::rollBackAtBoot).
    bool countBoot(bool onProbation);

    // An image written and checked, to boot next. `automatic`: installed by itself, not asked for (issue #52),
    // said so once it is confirmed. Written here, with the image, and nowhere else.
    void installed(const std::string& version, const std::string& from, bool automatic);
    // At start: the version that was installed but isn't the one running, which the bootloader undid; ""
    // if none. Said once: it is then the version that failed here (Q168).
    std::string takeRollback(const std::string& running);
    // Probation passed: the line for the record of updates ("v0.31.0 installed by itself, from v0.30.0").
    std::string confirmed(const std::string& running);
    // Probation failed and the device goes back: the previous firmware will find it (takeRollback).
    void rollingBack();
    std::string failed() const;  // the version that rolled back here, "" if none

    // The daily check (Q165): the day (since 1970) it last ran, and the newer release it found ("" if none).
    int32_t lastCheckDay() const;
    void checkedOn(int32_t day);
    void forgetToday() { checkedOn(0); }
    std::string found() const;
    void setFound(const std::string& tag);

   private:
    std::string text(const char* key) const;
    KeyValueStore& store_;
};

}  // namespace roro::release
