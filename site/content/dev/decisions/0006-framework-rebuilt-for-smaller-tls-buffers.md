+++
title = "The framework is rebuilt with our own SDK settings, for smaller TLS buffers"
description = "Superseded in part by ADR 0013 (2026-11-23): the firmware is built by ESP-IDF itself, so nothing is rebuilt: the settings are idf/sdkconfig.defaults, applied at the next build and checked by idf/check_sdkconfig.py. The TLS…"
weight = 6

[extra]
docs = true
source = "docs/adr/0006-framework-rebuilt-for-smaller-tls-buffers.md"
tag = "ADR 0006"
+++
**Superseded in part by [ADR 0013](/dev/decisions/0013-esp-idf-without-arduino/) (2026-11-23):** the firmware is built by ESP-IDF itself, so nothing is rebuilt: the settings are `idf/sdkconfig.defaults`, applied at the next build and checked by `idf/check_sdkconfig.py`. The TLS choices below, and what *Later* says of the dynamic buffers, still hold.

Arduino-ESP32 ships its ESP-IDF libraries prebuilt, with one `sdkconfig` for every ESP32-S3 board. Its TLS settings give every connection a 16 KB receive buffer and a 16 KB send buffer for its whole life. On a device with no PSRAM and about 340 KB of RAM, an IRC connection over TLS left a 12.6 KB low in M2, against a 40 KB floor.

Those settings are compiled into the libraries, so changing them means rebuilding them. pioarduino supports this as a "hybrid compile": `custom_sdkconfig` in `platformio.ini` lists the settings, and the build regenerates the framework's libraries from ESP-IDF (the same 5.5.5 the prebuilt ones come from) before building the app. We set:

- `MBEDTLS_ASYMMETRIC_CONTENT_LEN`, with 16 KB to receive (servers send full TLS records) and **4 KB to send** (IRC lines are short): 12 KB less per connection.
- `MBEDTLS_DYNAMIC_BUFFER`, `DYNAMIC_FREE_CONFIG_DATA`, `DYNAMIC_FREE_CA_CERT`: buffers allocated when needed, and handshake-only data (the CA chain) freed once connected. Asked for from the start, but in the firmware only since 2026-11-20: see *Later* below.

The rebuild also follows the board definition instead of the generic one: PSRAM support is off (the Cardputer ADV has none) and the flash size is 8 MB.

## Consequences

- With IRC connected over TLS, a Debug Build has 78 KB free and a 59 KB low (it was 31 KB and 12.6 KB), and 46 KB at the lowest under the heaviest combined load measured (IRC, two refused installs, a 1.6 MB put and get).
- The first build after a fresh checkout, or after changing `custom_sdkconfig`, takes about 4 minutes instead of 45 s: it downloads ESP-IDF into the PlatformIO volume and compiles it. Later builds reuse it.
- Everything the firmware depends on was checked in the regenerated `sdkconfig`: app rollback, core dumps to flash (ELF), the 5 s task watchdog, FreeRTOS run-time stats, the certificate bundle. Not the TLS settings themselves, as it turned out (*Later*): since 2026-11-19 the build checks every one (`scripts/check_sdkconfig.py`).
- The project now owns its partition table (`default_8MB.csv`, identical to the framework's), which the hybrid build requires. Changing it would break updates over the air: the app slots must stay where they are.
- Generated files (`sdkconfig.*`, `managed_components/`, `.dummy/`) are ignored by git.
- A TLS server that sends records over 16 KB would still fail, as before; one that needs us to send records over 4 KB would now fail. Neither happens with IRC.

## Later (2026-11-19)

The architecture re-check found that the three dynamic-buffer settings were never in the firmware. ESP-IDF's Kconfig allows `MBEDTLS_DYNAMIC_BUFFER` only without DTLS, and Arduino's base configuration has DTLS on, so the rebuild dropped all three without a word; and even with them, Arduino's prebuilt link flags lack the `--wrap=mbedtls_ssl_*` that route mbedTLS through ESP-IDF's dynamic code. Every connection since this rebuild has had static buffers, 16.3 KB to receive and 4.3 KB to send (16,717 and 4,429 bytes), for its whole life. The figures above are true, and were measured on those. Of the rebuild's own step (54 → 78 KB free, 34 → 59 KB low, M2.md), 12 KB is the smaller send buffer; the rest was not attributed (likely the board's settings, such as PSRAM support off). The earlier steps of M2 (stacks, mDNS) account for the remainder.

Built for a test with DTLS off and the wraps added (never merged), dynamic buffers kept the low during a TLS handshake 24 KB higher (57.3 KB against 33.7 KB, from 93 KB free; an update check 55.2 against 28.0 KB), with the same heap at rest. But a server sending its certificate in 512-byte records (`openssl s_server -max_send_frag 512`) corrupted the heap during the handshake, and the device restarted (a panic in the heap allocator, under `mbedtls_ssl_parse_certificate`, called through the dynamic wrapper): mbedTLS 3.6 reassembles a handshake message split across records into a buffer the dynamic code sized for the first record only. The static build handles the same server. Any TLS server can do it, and the Gemini App connects to any, so dynamic buffers stay out until ESP-IDF fixes this; the three settings are gone from `platformio.ini`. (Reversed the next day: below.)

The same check found that the rebuild does not start from Arduino's base configuration: pioarduino's reinstall does nothing in this project's PlatformIO volume (its path has no `.platformio`), so each rebuild starts from the last one's resolved configuration, and a setting removed from `custom_sdkconfig` stays in the libraries.

## Later (2026-11-20): dynamic buffers, the crash accepted

The owner chose the 24 KB over the crash: this is a hobby device. The dynamic buffers are in the firmware, with DTLS off (nothing here uses it: only `NetworkClientSecure` links mbedTLS's TLS, over TCP) and the twelve `--wrap` flags of ESP-IDF's mbedtls `CMakeLists.txt` in `build_flags`.

How often it would happen: a scan made TLS 1.2 handshakes, as the device does (its TLS 1.3 is off), and looked for a handshake message split over records. None of the device's own servers did (`git.twis.la`, Libera, the four capsules on the Gemini start page), nor 16 IRC networks, nor 57 large websites and APIs; 3 of the 2,808 Gemini capsules that answered, of Kennedy's known hosts, did, all in 512-byte records. Those three are refused by name, by the Gemini App and the `tls` command (`lib/net/src/tls_blocklist.cpp`), and a new one found goes on that list.

What is accepted: a server that splits its handshake overflows the heap and restarts the device. The bytes written past the buffer are the server's, and they arrive before its certificate is checked, so whoever sits between the device and a server (a hostile Wi-Fi network) can do it to any connection, the update check's included. A second known flaw drops a connection instead: a record header split over two TCP segments on a non-blocking socket, as Arduino's are, is lost (esp-idf PR #19410, open).

ESP-IDF fixed the first on its master branch on 2026-09-23 (commits `c21756db34`, sizing the buffer for the whole handshake message, `833142f655`, refusing any read past the buffer, and `cd23f4cbb5`, an alert followed by a record), after mbedTLS 4: not in `release/v5.5` or `release/v6.0`. When the framework brings them, the list can go.

The free-heap thresholds before a TLS connection (80 KB for an update check, 70 for `tls`, 60 for IRC, 55 for a Gemini fetch) stay as they were: an open connection now takes a block back for each record it receives, up to 16,749 bytes at any moment, so the memory a lower threshold would hand out is not reliably free. What changed with them: each also wants one free block of 17 KB (`lib/net/src/tls_room.h`), since a full record must fit in one piece; Gemini checks again before each redirect, a new handshake; an update check or install makes IRC step aside whenever it is connected, and the daily check waits while it is, by IRC's state rather than the heap (Q172), and counts its task's stack before it starts; HTTPS requests, `update probe` with them, refuse the blocked hosts too.

## Later (2026-11-23): the thresholds measured, and lowered

The thresholds above were never measured as such: each was a TLS peak of "about 52 KB" (static buffers, ADR 0009) and a margin of its own. The firmware now measures what a feature costs: `mem mark`, the feature, `mem peak`, in one Debug Console session (a new console connection itself takes about 20 KB for a moment, so a reading across two connections counts it). Measured on v0.30.0-122 with dynamic buffers, Bluetooth off (105 KB free, largest block 60 KB) and on (54 KB, 31.7 KB):

| | At the most, from rest | Held while it runs |
|---|---|---|
| `tls` (12 KB task) | 37 KB | |
| An update check (7 KB task) | 35 KB | |
| A Gemini fetch (6 KB task) | 25 KB for a small page; 36 to 43 KB for a 165 KB one, 11 KB of it in memory | the page |
| IRC connecting (6 KB task) | 44 KB | 28 KB |
| An SSH session | 59 KB | 49 KB |
| An SCP copy of a 33 KB file | 72 KB up, 83 KB down | |
| The mesh starting | 28 KB | 18 KB |
| Idle, the mesh, Wi-Fi, the VPN and the phone moving | 3 to 7 KB | |

So each threshold is now its feature's measured cost and a 10 KB margin, written once in `lib/core/src/memory_room.h`; one checked inside its own task counts that task's stack as already taken. `tls` 35 KB in its task (it was 70), an update check's answer 38 (64), a Gemini start 40 and 30 left once a page is in (55 and 40: the owner's choice, so that a page of about 20 KB fits beside Bluetooth), IRC 48 (60), SSH 69 (75), SCP 93 (75 was below what a download takes). An install keeps its 80 KB (65 measured on 2026-11-20), and the 17 KB block each TLS connection also wants stays.

What *Later (2026-11-20)* feared, a full record arriving on top of a lower threshold, was tried beside Bluetooth: a 165 KB Gemini page, read in 16 KB records, took the heap to 18.6 KB at the lowest, its largest block to 9 KB, and its last record (the server's close) found no 12 KB block: the page was whole, and the failure was the connection's end. That is the edge, and the 10 KB margin is what keeps it there. Later the same night, the same page went lower: 8 to 14 KB, once 3 KB, the largest block 5 to 6 KB, while it was received (its handshake's 19 KB, a full record and the 4 KB written to the card at a time, about 35 KB), its window loaded after that within the floors. Gemini's start threshold was measured on a small page, which never gets full records. The owner kept the thresholds (2026-11-24); asking servers for smaller records (TLS's maximum fragment length) is issue #176. A 200 KB SCP download, on the other hand, crashed the device: a data packet (up to 32 KB as libssh comes) found no room in the channel's buffer, libssh freed the buffer, and `ssh_scp_close` read through NULL. Fixed the same day: libssh is built with 4 KB packets (`CHANNEL_MAX_PACKET`), and patched to return an error when the buffer is gone (`idf/patches/LibSSH-ESP32`). A download then took 78 KB whatever its size (200 KB in 2.4 s, the heap no lower than 25 KB, its largest block 16 KB), an upload 73, an SSH session 61: SCP's threshold is 88 KB, SSH's 71.


## Later (2026-11-24): smaller records asked for, and ESP-IDF's fix carried

TLS's maximum fragment length (RFC 6066) lets a client ask for records of 4 KB at most. ESP-IDF 5.5's mbedTLS has it compiled in, and the dynamic buffers size the receive buffer to each record, so a server that agrees costs 4.2 KB per record instead of 16.7 (issue #176). A scan asked, in a TLS 1.2 ClientHello as the device's: 292 of the 2,808 Gemini capsules agreed (about 190 of 665 distinct servers; many capsules share one), three of the four on the start page (not `geminiprotocol.net`), and Libera, OFTC, Rizon and DALnet; `git.twis.la` doesn't. No server refused the connection for being asked.

A server that agrees also splits its handshake into 4 KB records: a certificate chain over 4 KB then comes in two, which is what overflows the heap (*Later (2026-11-20)*). That was 10 capsules (`mozz.us` and `astrobotany.mozz.us` among them) and the four IRC networks. So the request comes with ESP-IDF's fix, carried until a release has it: its master branch's three commits (`c21756db34`, `833142f655`, `cd23f4cbb5`) and a fourth of ours (`idf/patches/esp-idf/`). The fourth sizes the TLS 1.2 Finished by its record again: the first fix gives every encrypted handshake record the largest buffer, so each handshake wanted a 16.7 KB block at its end, and beside Bluetooth one to Libera failed for want of it. `idf/CMakeLists.txt` copies the dynamic buffers' folder into the build folder, patches it there and builds mbedTLS from the copy, in CI as locally; a patch that stops applying stops the build.

Only the Gemini App asks (`TlsClient::askForSmallRecords`): its pages are what full records were a problem for. IRC's lines are short, and `git.twis.la` ignores the request.

Measured beside Bluetooth, the phone connected, `mem mark` and `mem peak` around `gemini get` of a 44 KB page (`cosmos.skyjake.fi`, 16 KB records, 4 KB when asked): it cost 46 KB before, its largest free block at 4 KB; 33 KB after, the largest block 15 KB. `mozz.us`, `astrobotany.mozz.us` and Libera, with their handshake split, connect. The three listed capsules no longer restart the device: their 512-byte records put the start of the certificate in the ServerHello's record, which the fix doesn't size for, and its bounds check refuses the record. They still can't be read, so the list stays, its message now "it sends its TLS handshake in pieces this device can't put together". What the fix also changes: whoever sits between the device and a server can no longer restart it this way, only break the connection. The thresholds stay as they are: a server that sends full records costs what it did.

## Later (2026-11-24, ESP-IDF 6.1.1)

ESP-IDF 6.1.1 still hasn't the dynamic buffers' fixes: they are on its master branch only. The four patches of `idf/patches/esp-idf` apply to it unchanged and build against mbedTLS 4, so they are still carried. mbedTLS 4 keeps no peer certificate after the handshake (`MBEDTLS_SSL_KEEP_PEER_CERTIFICATE` is off by default, about 4 KB a connection saved, and even on it kept none for a connection that checks nothing), and calls no verify callback under `VERIFY_NONE`. So a connection that pins its server (Gemini, IRC) is made with `VERIFY_OPTIONAL` and its result ignored, and `TlsClient`'s verify callback takes the server certificate's SHA-256 during the handshake; the `tls` command asks it to copy the chain too, which it parses to show and check (`keepCertificates()`). Connections checked against ESP-IDF's bundle keep the bundle's own callback, and have no fingerprint (nothing asks for one).
