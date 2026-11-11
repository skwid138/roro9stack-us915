// Dev-only (probe-ble-heap): lib/irc/src/base64.h shadows the core's "base64.h" that Arduino's BLE
// library includes; declare the core's class (same guard) before anything else.
#pragma once
#ifdef __cplusplus
#include <WString.h>
#ifndef CORE_BASE64_H_
#define CORE_BASE64_H_
class base64 {
public:
  static String encode(const uint8_t *data, size_t length);
  static String encode(const String &text);
};
#endif
#endif
