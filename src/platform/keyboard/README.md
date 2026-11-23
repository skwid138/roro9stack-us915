# The Cardputer ADV's keyboard

The keyboard code of M5Stack's M5Cardputer library, 1.1.1 (github.com/m5stack/M5Cardputer, MIT), with its
copy of Adafruit's TCA8418 driver (BSD; the notices are in each file's header): the key map, the
modifiers and the TCA8418 reader as they were, so that keys behave the same.

Changed for roro9stack, each marked in the code: no Arduino (the reader's interrupt pin on ESP-IDF's GPIO,
platform/gpio_isr.h), the includes flattened into this folder, and only the ADV (the original
Cardputer's I/O-matrix reader left out). platform/cardputer.h starts it with M5Unified.
