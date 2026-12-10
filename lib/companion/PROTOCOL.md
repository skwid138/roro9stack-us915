# MeshCore companion protocol: byte-level reference (subset)

The specification lib/companion implements (M6, Q321), read from upstream MeshCore at commit `81dbae592ffad40b4212bc0b37e82b38da08f4bc` (firmware `v1.18.0`, `FIRMWARE_VER_CODE 14`, build date `"15 Oct 2026"`, `MyMesh.h:7-15`), the same pin as lib/meshcore_upstream. Citations are to files of that commit; none of them is vendored here.
The firmware code is the spec. Where the upstream `docs/companion_protocol.md` disagrees with the code, the code wins, and the disagreement is noted. Where ours deliberately differs: section 8.

Path abbreviations used in citations:

| Short | Path |
|---|---|
| `MyMesh.cpp`, `MyMesh.h`, `NodePrefs.h`, `main.cpp` | `examples/companion_radio/…` |
| `SBI.cpp`, `SBI.h` | `src/helpers/esp32/SerialBLEInterface.{cpp,h}` |
| `BSI.h` | `src/helpers/BaseSerialInterface.h` |
| `MSI.h` | `src/helpers/MultiSerialInterface.h` |
| `BCM.cpp`, `BCM.h` | `src/helpers/BaseChatMesh.{cpp,h}` |
| `ContactInfo.h`, `ChannelDetails.h` | `src/helpers/…` |
| `MeshCore.h`, `Packet.cpp`, `Packet.h`, `Mesh.h` | `src/…` |

Conventions, which hold everywhere unless a field says otherwise:
- All multi-byte integers are **little-endian**. The firmware `memcpy`s native ESP32/nRF52/RP2040 integers, so "LE" here means "native LE" (for example `MyMesh.cpp:183-190`).
- Byte 0 of every frame is the code (CMD_*, RESP_CODE_*, or PUSH_CODE_*). Codes `>= 0x80` are unsolicited pushes. Codes `< 0x80` are replies to a command, but a few of them (the queued message frames) are only delivered as replies to `CMD_SYNC_NEXT_MESSAGE`.
- Frames have no length prefix and no checksum. The frame length is the BLE write or notification length.
- "Text" fields at the end of a frame are raw bytes running to the end of the frame, with **no NUL terminator** and no validation (the comments say `// TODO: UTF-8 ??`, `MyMesh.cpp:461,577`). Fixed-width string fields are described individually, because their padding differs.
- `PUB_KEY_SIZE = 32`, `MAX_PATH_SIZE = 64`, `MAX_PACKET_PAYLOAD = 184` (`MeshCore.h:8,20,22`). `MAX_TEXT_LEN = 160` (`10*CIPHER_BLOCK_SIZE`, `BCM.h:8`). `MAX_FRAME_SIZE = 176` (`BSI.h:5`).

---

## 1. BLE transport (ESP32, `SerialBLEInterface`)

### 1.1 GATT layout
This is a Nordic-UART-style service (`SBI.cpp:7-9`).

| Role | UUID | Properties | Permissions | Direction |
|---|---|---|---|---|
| Service | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` | – | – | – |
| **RX** (app writes commands) | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` | `PROPERTY_WRITE` only (no WRITE_NR) | `ESP_GATT_PERM_WRITE_ENC_MITM` | app → radio (`SBI.cpp:49-51`) |
| **TX** (radio notifies replies and pushes) | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` | `PROPERTY_READ \| PROPERTY_NOTIFY`, plus a CCCD (`BLE2902`) | `ESP_GATT_PERM_READ_ENC_MITM` | radio → app (`SBI.cpp:45-47`) |

- The service UUID is added to the advertising data (`SBI.cpp:53`).
- RX has only `PROPERTY_WRITE`, so the characteristic advertises write-with-response only. Inferred: whether Bluedroid also accepts write-without-response on it was not verified, so a reimplementation that wants to be lenient can accept both. The upstream doc recommends write-with-response.
- The CCCD descriptor gets default permissions (inferred: not encryption-gated).

### 1.2 Framing
- **One write is one command frame. One notification is one reply or push frame.** There is no fragmentation, reassembly, or length header. `onWrite` takes `getData()`/`getLength()` of a single write as a whole frame (`SBI.cpp:114-129`). `checkRecvFrame` notifies one queued frame per `setValue()+notify()` (`SBI.cpp:196-209`).
- **Max frame size: 176 bytes** (`MAX_FRAME_SIZE`, `BSI.h:5`, comment "+4 for transport codes"). An incoming write longer than 176 bytes is **silently dropped**, with no error reply (`SBI.cpp:118-119`). `writeFrame` refuses frames longer than 176 bytes and returns 0 (`SBI.cpp:168-172`).
- **MTU**: `BLEDevice::setMTU(MAX_FRAME_SIZE)`, so the local ATT MTU is 176 (`SBI.cpp:29`). Inferred: the negotiated MTU is `min(central request, 176)`, which gives an ATT payload of `MTU-3`. That is **at most 173 bytes** per notification or write. Frames of 174–176 bytes, which only text-carrying frames can reach, would be truncated by the stack. The firmware does not guard against this. The app has to request a larger MTU (the upstream doc says `requestMtu(512)`), otherwise the 23-byte default caps frames at 20 bytes.
- MTU changes are only logged (`SBI.cpp:100-102`).

### 1.3 Queues and flow control
- **Inbound queue**: a FreeRTOS static queue of `FRAME_QUEUE_SIZE = 4` frames (`SBI.h:23-33`, created at `SBI.h:64-66`). `onWrite` pushes with a 0 timeout. If the queue is full, the frame is **dropped silently** (`SBI.cpp:125-127`). The ATT write still succeeds, so the app does not learn about the drop. The main loop pops at most one frame per `checkRecvFrame()` call (`SBI.cpp:211-216`). `MyMesh::loop` calls this once per loop (`MyMesh.cpp:2388-2391`).
- **Outbound queue**: a plain array of 4 frames (`SBI.h:32-33`). `writeFrame` appends and returns `len`. It returns **0, dropping the frame, if the queue is full or `deviceConnected` is false** (`SBI.cpp:174-186`). The firmware never retries a dropped frame.
- **Pacing**: each `checkRecvFrame()` sends at most one queued frame, and only if `millis() >= _last_write + 60` (`BLE_WRITE_MIN_INTERVAL = 60 ms`, `SBI.cpp:189,196-209`). `isWriteBusy()` is true within 60 ms of the last notify (`SBI.cpp:191-193`). Only the contacts iterator consults it (`MyMesh.cpp:2392-2394`).
- **Consequence**: a burst of more than 4 outbound frames within about 60 ms loses frames. Command replies are usually 1–2 frames. The contacts stream is paced, at most one contact per loop iteration and only when not write-busy.
- **Single-command discipline (inferred, upstream doc §Command Sequencing)**: send one command and wait for its reply, with a timeout of about 5 s.
- `MultiSerialInterface` wraps BLE, USB, and WiFi. `writeFrame` writes to **all enabled interfaces**. `checkRecvFrame` returns the first frame found on any enabled interface. `isConnected` is true if **any** interface is connected (`MSI.h:117-198`).

### 1.4 Connection, pairing, and security
- Security setup (`SBI.cpp:31-33`): `BLESecurity sec; sec.setStaticPIN(pin_code); sec.setAuthenticationMode(ESP_LE_AUTH_REQ_SC_MITM_BOND);`, giving **LE Secure Connections + MITM + bonding with a static 6-digit passkey**.
  - Inferred from the arduino-esp32 `BLESecurity::setStaticPIN` implementation, which is not in this checkout: it sets `ESP_BLE_SM_SET_STATIC_PASSKEY` to the PIN, sets the **IO capability to `ESP_IO_CAP_OUT` (DisplayOnly)**, sets the init/response key masks to `ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK`, and sets the auth mode. The explicit `setAuthenticationMode(SC_MITM_BOND)` call after it overrides that auth mode. The result is **Passkey Entry: the radio "displays" (static PIN), the phone types it**.
  - Callbacks: `onPassKeyRequest` returns the PIN (`SBI.cpp:58-61`). `onConfirmPIN` always returns `true` (`SBI.cpp:67-70`). `onSecurityRequest` always returns `true` (`SBI.cpp:72-75`).
- **"Connected" means authenticated.** `deviceConnected = true` is set only in `onAuthenticationComplete` when `cmpl.success` (`SBI.cpp:77-81`). On failure, the radio disconnects the peer and re-advertises after 1000 ms (`SBI.cpp:82-87`). `onConnect` only records the `conn_id` (`SBI.cpp:95-98`).
  - Until authentication completes, `writeFrame` drops everything (`SBI.cpp:174`).
  - Because both characteristics need `ENC_MITM`, the phone's first access triggers pairing. Inferred: a bonded phone reconnecting triggers re-encryption, which fires `onAuthenticationComplete` again.
- **Advertising**:
  - Advertising starts in `enable()` (`SBI.cpp:138-154`).
  - When `checkRecvFrame` sees that `deviceConnected` became true, advertising is stopped, so the radio serves one central at a time (`SBI.cpp:228-235`).
  - On disconnect: `deviceConnected = false`, and advertising restarts 1000 ms later (`ADVERT_RESTART_DELAY`), only if `getConnectedCount()==0` (`SBI.cpp:104-110, 218-245`).
  - On disconnect, `clearBuffers()` empties both the inbound and outbound queues (`SBI.cpp:133-136, 219-220`).
- **Advertised name**:
  - `dev_name = BLE_NAME_PREFIX + node_name` (`SBI.cpp:23-24`). The prefix defaults to `"MeshCore-"` (`MyMesh.h:65-67`).
  - `node_name` is taken from prefs **at boot** (`main.cpp:209`), so `CMD_SET_ADVERT_NAME` changes the BLE name only after a reboot.
  - If the name is exactly `"@@MAC"`, it is replaced by 12 uppercase hex digits of the eFuse MAC, written in reversed byte order (`SBI.cpp:16-22`).
  - The default `node_name` is 8 uppercase hex chars of the first 4 pubkey bytes (`mesh::Utils::toHex`, `src/Utils.cpp:177-187`), unless `ADVERT_NAME` is set. Persisted prefs override both (`MyMesh.cpp:958-980`).
  - The `dev_name` buffer is 48 bytes (`SBI.cpp:23`).
  - Inferred: which of the advertisement or the scan response carries the name depends on arduino-esp32 `BLEAdvertising` defaults. A 128-bit UUID (18 bytes) + flags (3) + `"MeshCore-xxxxxxxx"` (19) exceeds 31 bytes.
- **PIN selection** (`main.cpp:188-205`):
  - If `prefs.ble_pin != 0`, that persisted PIN is used.
  - Otherwise, if a display exists and `BLE_PIN_CODE == 123456`, a **random PIN in [100000, 999999] is generated every boot** (shown on the display).
  - Otherwise `BLE_PIN_CODE` is used (a build flag, typically `123456`).
  - `CMD_SET_DEVICE_PIN` (37) accepts 0 or 100000–999999 (`MyMesh.cpp:1839-1852`). It takes effect at the next boot.

---

## 2. Code tables (all codes defined at this commit)

### 2.1 Commands, app → radio (`MyMesh.cpp:9-68`)

In subset: what ours answers, and from which step; how it differs from upstream is in section 8. Anything else is `01 01`.

| Dec | Hex | Name | In subset |
|---|---|---|---|
| 1 | 0x01 | CMD_APP_START | ✔ |
| 2 | 0x02 | CMD_SEND_TXT_MSG | ✔ |
| 3 | 0x03 | CMD_SEND_CHANNEL_TXT_MSG | ✔ |
| 4 | 0x04 | CMD_GET_CONTACTS | ✔ |
| 5 | 0x05 | CMD_GET_DEVICE_TIME | ✔ |
| 6 | 0x06 | CMD_SET_DEVICE_TIME | ✔ |
| 7 | 0x07 | CMD_SEND_SELF_ADVERT | ✔ |
| 8 | 0x08 | CMD_SET_ADVERT_NAME | ✔ |
| 9 | 0x09 | CMD_ADD_UPDATE_CONTACT | ✔ |
| 10 | 0x0A | CMD_SYNC_NEXT_MESSAGE | ✔ |
| 11 | 0x0B | CMD_SET_RADIO_PARAMS | ✔ (M7 step 3, Q482: under Settings' rules) |
| 12 | 0x0C | CMD_SET_RADIO_TX_POWER | ✔ (M7 step 3, Q482: under Settings' rules) |
| 13 | 0x0D | CMD_RESET_PATH | ✔ |
| 14 | 0x0E | CMD_SET_ADVERT_LATLON | ✔ (M7 step 3, Q483) |
| 15 | 0x0F | CMD_REMOVE_CONTACT | ✔ |
| 16 | 0x10 | CMD_SHARE_CONTACT | ✔ (M7 step 3, Q481) |
| 17 | 0x11 | CMD_EXPORT_CONTACT | ✔ (M7 step 3, Q481) |
| 18 | 0x12 | CMD_IMPORT_CONTACT | ✔ (M7 step 3, Q481) |
| 19 | 0x13 | CMD_REBOOT | ✔ (M7 step 3, Q486) |
| 20 | 0x14 | CMD_GET_BATT_AND_STORAGE (was GET_BATTERY_VOLTAGE) | ✔ |
| 21 | 0x15 | CMD_SET_TUNING_PARAMS | refused, `01 01` (Q482) |
| 22 | 0x16 | CMD_DEVICE_QUERY | ✔ |
| 23 | 0x17 | CMD_EXPORT_PRIVATE_KEY | `0F` DISABLED (Q484) |
| 24 | 0x18 | CMD_IMPORT_PRIVATE_KEY | `0F` DISABLED (Q484) |
| 25 | 0x19 | CMD_SEND_RAW_DATA | ✔ (M7 step 3, Q490) |
| 26 | 0x1A | CMD_SEND_LOGIN | ✔ (any node from M7 step 2, Q462) |
| 27 | 0x1B | CMD_SEND_STATUS_REQ | ✔ (M7 step 2, Q478) |
| 28 | 0x1C | CMD_HAS_CONNECTION | ✔ |
| 29 | 0x1D | CMD_LOGOUT | ✔ |
| 30 | 0x1E | CMD_GET_CONTACT_BY_KEY | ✔ |
| 31 | 0x1F | CMD_GET_CHANNEL | ✔ |
| 32 | 0x20 | CMD_SET_CHANNEL | ✔ |
| 33 | 0x21 | CMD_SIGN_START | ✔ (M7 step 3, Q488: 2 KB) |
| 34 | 0x22 | CMD_SIGN_DATA | ✔ (M7 step 3, Q488) |
| 35 | 0x23 | CMD_SIGN_FINISH | ✔ (M7 step 3, Q488) |
| 36 | 0x24 | CMD_SEND_TRACE_PATH | ✔ (M7 step 2, Q479) |
| 37 | 0x25 | CMD_SET_DEVICE_PIN | refused, `01 01` (Q322, Q485) |
| 38 | 0x26 | CMD_SET_OTHER_PARAMS | ✔ (M7 step 1, Q423: what the device does) |
| 39 | 0x27 | CMD_SEND_TELEMETRY_REQ | ✔ (M7 step 1) |
| 40 | 0x28 | CMD_GET_CUSTOM_VARS | ✔ (M7 step 3, Q489: `gps`) |
| 41 | 0x29 | CMD_SET_CUSTOM_VAR | ✔ (M7 step 3, Q489: `gps`) |
| 42 | 0x2A | CMD_GET_ADVERT_PATH | ✔ |
| 43 | 0x2B | CMD_GET_TUNING_PARAMS | ✔ (M7 step 3, Q482) |
| 44–49 | 0x2C–0x31 | *(parked, "potentially for WiFi")* | |
| 50 | 0x32 | CMD_SEND_BINARY_REQ | ✔ (M7 step 1) |
| 51 | 0x33 | CMD_FACTORY_RESET | ✔ (M7 step 3, Q487: after a yes on the device) |
| 52 | 0x34 | CMD_SEND_PATH_DISCOVERY_REQ | ✔ (M7 step 2, Q479) |
| 53 | 0x35 | *(not defined)* | |
| 54 | 0x36 | CMD_SET_FLOOD_SCOPE_KEY (v8+) | ✔ (M7 step 1, Q439: stored) |
| 55 | 0x37 | CMD_SEND_CONTROL_DATA (v8+) | ✔ (M7 step 1) |
| 56 | 0x38 | CMD_GET_STATS (v8+) | ✔ (M7 step 1) |
| 57 | 0x39 | CMD_SEND_ANON_REQ | ✔ (M7 step 1) |
| 58 | 0x3A | CMD_SET_AUTOADD_CONFIG | ✔ (M7 step 1, Q437: what the device does) |
| 59 | 0x3B | CMD_GET_AUTOADD_CONFIG | ✔ (M7 step 1) |
| 60 | 0x3C | CMD_GET_ALLOWED_REPEAT_FREQ | ✔ (M7 step 1) |
| 61 | 0x3D | CMD_SET_PATH_HASH_MODE | ✔ (M7 step 3, Q490) |
| 62 | 0x3E | CMD_SEND_CHANNEL_DATA | ✔ (M7 step 1) |
| 63 | 0x3F | CMD_SET_DEFAULT_FLOOD_SCOPE | ✔ (M7 step 1, Q439: stored) |
| 64 | 0x40 | CMD_GET_DEFAULT_FLOOD_SCOPE | ✔ (M7 step 1) |
| 65 | 0x41 | CMD_SEND_RAW_PACKET | ✔ (M7 step 3, Q490) |
| 66 | 0x42 | CMD_RUN_CLI_COMMAND (v14+) | ✔ (M7 step 1, Q431: the device's own commands) |

`CMD_GET_STATS` sub-types: `STATS_TYPE_CORE 0`, `RADIO 1`, `PACKETS 2` (`MyMesh.cpp:71-73`).

**Unknown code, or a known code whose length or argument guard fails**: the final `else` replies `01 01` (`RESP_CODE_ERR`, `ERR_CODE_UNSUPPORTED_CMD`) (`MyMesh.cpp:2059-2061`). Many handlers put their minimum length in the `if` condition, so a too-short frame also gets `ERR 01`, not `ILLEGAL_ARG`. The minimum length is listed per command below.

### 2.2 Response codes, radio → app (`MyMesh.cpp:75-104`)

| Dec | Hex | Name |
|---|---|---|
| 0 | 0x00 | RESP_CODE_OK |
| 1 | 0x01 | RESP_CODE_ERR |
| 2 | 0x02 | RESP_CODE_CONTACTS_START |
| 3 | 0x03 | RESP_CODE_CONTACT |
| 4 | 0x04 | RESP_CODE_END_OF_CONTACTS |
| 5 | 0x05 | RESP_CODE_SELF_INFO |
| 6 | 0x06 | RESP_CODE_SENT |
| 7 | 0x07 | RESP_CODE_CONTACT_MSG_RECV (app ver < 3) |
| 8 | 0x08 | RESP_CODE_CHANNEL_MSG_RECV (app ver < 3) |
| 9 | 0x09 | RESP_CODE_CURR_TIME |
| 10 | 0x0A | RESP_CODE_NO_MORE_MESSAGES |
| 11 | 0x0B | RESP_CODE_EXPORT_CONTACT |
| 12 | 0x0C | RESP_CODE_BATT_AND_STORAGE |
| 13 | 0x0D | RESP_CODE_DEVICE_INFO |
| 14 | 0x0E | RESP_CODE_PRIVATE_KEY |
| 15 | 0x0F | RESP_CODE_DISABLED |
| 16 | 0x10 | RESP_CODE_CONTACT_MSG_RECV_V3 (app ver ≥ 3) |
| 17 | 0x11 | RESP_CODE_CHANNEL_MSG_RECV_V3 (app ver ≥ 3) |
| 18 | 0x12 | RESP_CODE_CHANNEL_INFO |
| 19 | 0x13 | RESP_CODE_SIGN_START |
| 20 | 0x14 | RESP_CODE_SIGNATURE |
| 21 | 0x15 | RESP_CODE_CUSTOM_VARS |
| 22 | 0x16 | RESP_CODE_ADVERT_PATH |
| 23 | 0x17 | RESP_CODE_TUNING_PARAMS |
| 24 | 0x18 | RESP_CODE_STATS (v8+) |
| 25 | 0x19 | RESP_CODE_AUTOADD_CONFIG |
| 26 | 0x1A | RESP_ALLOWED_REPEAT_FREQ (sic, no `_CODE_`) |
| 27 | 0x1B | RESP_CODE_CHANNEL_DATA_RECV |
| 28 | 0x1C | RESP_CODE_DEFAULT_FLOOD_SCOPE |
| 29 | 0x1D | RESP_CODE_CLI_REPLY (v14+) |

### 2.3 Push codes, radio → app, unsolicited (`MyMesh.cpp:117-133`)

| Hex | Name |
|---|---|
| 0x80 | PUSH_CODE_ADVERT |
| 0x81 | PUSH_CODE_PATH_UPDATED |
| 0x82 | PUSH_CODE_SEND_CONFIRMED |
| 0x83 | PUSH_CODE_MSG_WAITING |
| 0x84 | PUSH_CODE_RAW_DATA |
| 0x85 | PUSH_CODE_LOGIN_SUCCESS |
| 0x86 | PUSH_CODE_LOGIN_FAIL |
| 0x87 | PUSH_CODE_STATUS_RESPONSE |
| 0x88 | PUSH_CODE_LOG_RX_DATA |
| 0x89 | PUSH_CODE_TRACE_DATA |
| 0x8A | PUSH_CODE_NEW_ADVERT |
| 0x8B | PUSH_CODE_TELEMETRY_RESPONSE |
| 0x8C | PUSH_CODE_BINARY_RESPONSE |
| 0x8D | PUSH_CODE_PATH_DISCOVERY_RESPONSE |
| 0x8E | PUSH_CODE_CONTROL_DATA (v8+) |
| 0x8F | PUSH_CODE_CONTACT_DELETED |
| 0x90 | PUSH_CODE_CONTACTS_FULL |

### 2.4 Error codes, byte 1 of `RESP_CODE_ERR` (`MyMesh.cpp:135-140`)

| Val | Name |
|---|---|
| 1 | ERR_CODE_UNSUPPORTED_CMD |
| 2 | ERR_CODE_NOT_FOUND |
| 3 | ERR_CODE_TABLE_FULL |
| 4 | ERR_CODE_BAD_STATE |
| 5 | ERR_CODE_FILE_IO_ERROR |
| 6 | ERR_CODE_ILLEGAL_ARG |

### 2.5 Other constants used in frames
- `ADV_TYPE_NONE 0, CHAT 1, REPEATER 2, ROOM 3, SENSOR 4` (`src/helpers/AdvertDataHelpers.h:7-11`).
- `TXT_TYPE_PLAIN 0, CLI_DATA 1, SIGNED_PLAIN 2, CLI_COMMAND 3` (`src/helpers/TxtDataHelpers.h:6-9`).
- Contact `flags` bits: `0x01` favourite, `0x02` telemetry base allowed, `0x04` telemetry location, `0x08` telemetry environment, `0x10` remote CLI allowed (`ContactInfo.h:29-33`).
- `OUT_PATH_UNKNOWN = 0xFF` (`ContactInfo.h:6`).
- **Encoded `path_len` byte** (`Packet.cpp:13-18`, `Packet.h:79-83`): bits 0–5 are the hop/hash count. Bits 6–7 are `hash_size-1` (hash sizes 1, 2, or 3; a value of 3 in bits 6–7, meaning size 4, is reserved and invalid). The byte length of the path is `count*size`, which must be ≤ 64. With 1-byte hashes (`path_hash_mode 0`), `path_len` is simply the hop count.

### 2.6 Common reply frames
- **OK**: `00` (1 byte) (`MyMesh.cpp:153-157`).
- **ERR**: `01 <err_code>` (2 bytes) (`MyMesh.cpp:158-163`).
- **DISABLED**: `0F` (1 byte) (`MyMesh.cpp:165-169`).

---

## 3. Commands in the subset

The notation `[a..b]` means an inclusive byte offset range. "Guard" is the condition in the handler's `if`. When a guard fails, execution falls through to `ERR UNSUPPORTED_CMD (01 01)` unless stated otherwise.

### 3.1 CMD_DEVICE_QUERY (0x16) → RESP_CODE_DEVICE_INFO (0x0D)
`MyMesh.cpp:1056-1075`. Guard: `len >= 2`.

Request:

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x16` |
| 1 | 1 | `app_target_ver`: the protocol version the app understands. Stored globally (`MyMesh.cpp:1057`). |

Reply (82 bytes):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x0D` |
| 1 | 1 | `FIRMWARE_VER_CODE` = 14 (`MyMesh.h:7`) |
| 2 | 1 | `MAX_CONTACTS / 2` (v3+). Default 100 gives 50; Heltec v3 BLE build 350 gives 175. The app multiplies by 2 (inferred). |
| 3 | 1 | `MAX_GROUP_CHANNELS` (v3+). Per build: 40 on most BLE boards, 8 or 1 on some. |
| 4 | 4 | `prefs.ble_pin` uint32 LE. This is the **persisted** PIN: 0 when the default or random PIN is in use, not the active PIN. |
| 8 | 12 | `FIRMWARE_BUILD_DATE`, ASCII. The field is `memset` 0 then `strcpy`, so it is NUL-padded (`"15 Oct 2026"` + NUL). |
| 20 | 40 | Manufacturer/board name, `StrHelper::strzcpy`: at most 39 chars, **NUL-padded** to 40 |
| 60 | 20 | `FIRMWARE_VERSION` (`"v1.18.0"`), strzcpy: at most 19 chars, NUL-padded |
| 80 | 1 | Client repeat enabled, 0/1 (v9+) |
| 81 | 1 | `path_hash_mode` (v10+), 0..2 |

**Version handshake**:
- The only negotiation is that the app tells the radio its version in byte 1. The radio tells the app `FIRMWARE_VER_CODE`.
- At this commit the firmware's only use of `app_target_ver` is `>= 3`, which selects the `_V3` message formats (`MyMesh.cpp:443, 561`).
- `app_target_ver` starts at 0 at boot (`MyMesh.cpp:907`). It is **never reset on disconnect**.
- The upstream doc's example sends `16 03`.
- Inferred: current official apps send a higher value. Treat anything ≥ 3 as "V3".
- Fields are appended over versions. Trailing fields were added at v3/v9/v10, so older parsers ignore the extra bytes.

### 3.2 CMD_APP_START (0x01) → RESP_CODE_SELF_INFO (0x05)
`MyMesh.cpp:1076-1117`. Guard: `len >= 8`.

Request:

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x01` |
| 1 | 7 | Reserved, ignored ("reserved future") |
| 8 | n | App name, raw bytes. Only debug-printed. The firmware NUL-terminates in place (`cmd_frame[len]=0`). |

Side effect: `_iter_started = false`, which aborts any in-progress `GET_CONTACTS` stream (`MyMesh.cpp:1083`).

Reply (58 + name_len bytes):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x05` |
| 1 | 1 | Advert type = `ADV_TYPE_CHAT` (1) |
| 2 | 1 | `tx_power_dbm` (int8 as byte) |
| 3 | 1 | `MAX_LORA_TX_POWER` |
| 4 | 32 | Own public key (Ed25519) |
| 36 | 4 | lat int32 LE, degrees × 1e6 (`sensors.node_lat * 1000000.0`, truncated) |
| 40 | 4 | lon int32 LE, degrees × 1e6 |
| 44 | 1 | `multi_acks` (v7+) |
| 45 | 1 | `advert_loc_policy` (0 = none, 1 = share) |
| 46 | 1 | Telemetry modes: `(env<<4) \| (loc<<2) \| base`, each 2 bits (v5+) |
| 47 | 1 | `manual_add_contacts` |
| 48 | 4 | freq uint32 LE, **kHz** (`prefs.freq` MHz × 1000) |
| 52 | 4 | bw uint32 LE, **Hz** (`prefs.bw` kHz × 1000) |
| 56 | 1 | sf |
| 57 | 1 | cr |
| 58 | n | `node_name`: `strlen` bytes, **no NUL, no padding**, n ≤ 31 |

### 3.3 CMD_GET_CONTACTS (0x04) → CONTACTS_START, CONTACT × k, END_OF_CONTACTS
Handler: `MyMesh.cpp:1238-1258`. Streaming: `MyMesh.cpp:2392-2409`. Iterator: `BCM.cpp:975-984`.

Request: `04` or `04 <since:uint32 LE>`. `since` is used only if `len >= 5`, otherwise 0.

Behaviour:
1. If a stream is already running (`_iter_started`), the reply is `ERR 04` (`BAD_STATE`) and nothing else happens.
2. Otherwise it sends `CONTACTS_START`:

   | Off | Size | Field |
   |---|---|---|
   | 0 | 1 | `0x02` |
   | 1 | 4 | uint32 LE **total** contact count (`getNumContacts()`, which excludes the 8 anon slots). This is **not** the filtered count. |

3. Then, asynchronously, one per main-loop pass: the pass must have received no command frame and must not be write-busy (60 ms since the last notify). For each contact slot from index 8 (`MAX_ANON_CONTACTS`) to the end, **if `contact.lastmod > since`** (strictly greater), it sends `RESP_CODE_CONTACT` (record below). It tracks `_most_recent_lastmod = max(lastmod of contacts sent)`.
4. At the end it sends `END_OF_CONTACTS` and clears `_iter_started`:

   | Off | Size | Field |
   |---|---|---|
   | 0 | 1 | `0x04` |
   | 1 | 4 | uint32 LE `_most_recent_lastmod`. This is **0 if no contact passed the filter**. Inferred: the app keeps its old `since` in that case. |

- Order is storage-array order: insertion order, with removals shifting the array (`BCM.cpp:892-906`).
- Other commands can be interleaved during the stream. A command frame received in a loop pass pre-empts the iterator step for that pass.
- The stream is **not** stopped by a disconnect. Frames written while disconnected are just dropped. Only `APP_START` or reaching the end resets it.

**Contact record** (`writeContactRespFrame`, `MyMesh.cpp:171-192`). This is 148 bytes including the code byte. It is used by `RESP_CODE_CONTACT` (0x03), `PUSH_CODE_NEW_ADVERT` (0x8A), and `CMD_GET_CONTACT_BY_KEY`'s reply.

| Off | Size | Field | Source |
|---|---|---|---|
| 0 | 1 | Code (0x03 / 0x8A) | |
| 1 | 32 | `pub_key` | `ContactInfo.h:9` (`id`) |
| 33 | 1 | `type` (ADV_TYPE_*) | `ContactInfo.h:11` |
| 34 | 1 | `flags` (bits §2.5) | `ContactInfo.h:12` |
| 35 | 1 | `out_path_len`: encoded path_len, `0xFF` = unknown, meaning send by flood | `ContactInfo.h:13` |
| 36 | 64 | `out_path`. The **whole 64-byte buffer** is copied. Bytes past `count*size` are whatever the struct holds: zeros for advert-created contacts (`memset`, `BCM.cpp:109`), but possibly stale bytes otherwise. | `ContactInfo.h:15` |
| 100 | 32 | `name`, strzcpy: at most 31 chars, **NUL-padded** | `ContactInfo.h:10` |
| 132 | 4 | `last_advert_timestamp` uint32 LE (by the **contact's** clock) | `ContactInfo.h:16` |
| 136 | 4 | `gps_lat` int32 LE ×1e6 | `ContactInfo.h:18` |
| 140 | 4 | `gps_lon` int32 LE ×1e6 | `ContactInfo.h:18` |
| 144 | 4 | `lastmod` uint32 LE (by **our** clock) | `ContactInfo.h:17` |

`sync_since` and the shared secret are not sent.

**Worked example**: `RESP_CODE_CONTACT`. All values are fake. pubkey `abcdef0123456789`×4, CHAT, favourite, 2-hop path `5a 7c` with 1-byte hashes, name "Alice", last_advert 1763000000 (`0x69153EC0`), lat 12345678, lon −7654321, lastmod 1763000100 (`0x69153F24`):
```
0000: 03 ab cd ef 01 23 45 67 89 ab cd ef 01 23 45 67
0010: 89 ab cd ef 01 23 45 67 89 ab cd ef 01 23 45 67
0020: 89 01 01 02 5a 7c 00 00 00 00 00 00 00 00 00 00
0030: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0040: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0050: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0060: 00 00 00 00 41 6c 69 63 65 00 00 00 00 00 00 00
0070: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0080: 00 00 00 00 c0 3e 15 69 4e 61 bc 00 4f 34 8b ff
0090: 24 3f 15 69
```
(148 bytes: type at 0x21, flags at 0x22, path_len at 0x23, path at 0x24, name at 0x64, ts at 0x84, lat at 0x88, lon at 0x8C, lastmod at 0x90.)

### 3.4 CMD_ADD_UPDATE_CONTACT (0x09) → OK / ERR
`MyMesh.cpp:1328-1348`. Parser: `updateContactFromFrame`, `MyMesh.cpp:194-217`. Guard: `len >= 36` (`1+32+2+1`).

Request: **the same layout as the contact record above**, with code `0x09`:
- `[1..32]` pubkey, `[33]` type, `[34]` flags, `[35]` out_path_len, `[36..99]` out_path (64), `[100..131]` name (32 raw bytes, **memcpy'd as-is**: the app must NUL-pad, and no NUL is enforced), `[132..135]` last_advert_timestamp.
- Optional: if `len >= 144`, `[136..139]` lat and `[140..143]` lat/lon.
- Optional: if `len >= 148` (and lat/lon are present), `[144..147]` lastmod.
- Quirk: the guard is only 36, but the parser **reads all fixed fields up to offset 135 regardless of `len`**, taking stale buffer bytes for a short frame. Send the full 136/144/148 bytes.

Behaviour:
- Lookup is by the full 32-byte key (`lookupContactByPubKey(pub_key, 32)`, `BCM.cpp:874-880`). It scans **all** slots, including the 8 anon slots.
- `last_mod` defaults to the RTC's current time if not supplied (`MyMesh.cpp:1331`).
- **Existing** contact: fields are overwritten (lat/lon only if supplied), `lastmod = last_mod`, the lazy save is scheduled 5 s later, and the reply is **OK**.
- **New** contact: a stack `ContactInfo` is filled. Inferred: lat/lon are uninitialised if not supplied. `sync_since = 0`, then `addContact` (`BCM.cpp:882-890`).
  - If `type == ADV_TYPE_NONE (0)`, it goes into a transient anon slot. Those are never listed by GET_CONTACTS and never saved (`MyMesh.cpp:2065-2067`).
  - If the table is full and overwrite-oldest is off, or every contact is a favourite, the reply is **ERR 03** (`TABLE_FULL`).
  - If overwrite-oldest is on, the oldest non-favourite (by lastmod) is evicted and `PUSH_CODE_CONTACT_DELETED` is pushed first (`BCM.cpp:88-103`, `MyMesh.cpp:342-349`).
  - Otherwise the reply is **OK**.

### 3.5 CMD_REMOVE_CONTACT (0x0F) → OK / ERR 02
`MyMesh.cpp:1349-1358`. **No length guard**: it reads `[1..32]` as the pubkey (full 32-byte match) regardless of length.
- If found and removed: deletes the stored advert blob, schedules the lazy save, replies **OK**.
- Otherwise: **ERR 02** (`NOT_FOUND`).
- Removal shifts later contacts down (`BCM.cpp:892-906`).

### 3.6 CMD_RESET_PATH (0x0D) → OK / ERR 02
`MyMesh.cpp:1317-1327`. Guard: `len >= 33`. `[1..32]` is the pubkey.
- If found: `out_path_len = 0xFF`, so the next send floods. `lastmod` is **not** changed. Lazy save. Replies **OK**.
- Otherwise: **ERR 02**.

### 3.7 CMD_SYNC_NEXT_MESSAGE (0x0A) → one queued frame, or NO_MORE_MESSAGES
`MyMesh.cpp:1415-1423`. No guard.
- If the offline queue is non-empty, it pops the head (FIFO, `MyMesh.cpp:248-260`) and writes it **verbatim**. The frame was fully built at receive time.
- Otherwise the reply is `0A` (1 byte).

The queued frames are built at receive time, in the format selected by `app_target_ver` **at that moment**. Messages received before any `DEVICE_QUERY` since boot are therefore queued in the legacy (<3) format, even if a V3 app syncs them later.

**RESP_CODE_CONTACT_MSG_RECV_V3 (0x10)** (`queueMessage`, `MyMesh.cpp:440-467`):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x10` |
| 1 | 1 | SNR × 4, int8 (`pkt->getSNR()*4`; `_snr` is stored ×4, `Packet.h:51,92`) |
| 2 | 1 | Reserved, 0 |
| 3 | 1 | Reserved, 0 |
| 4 | 6 | Sender pubkey prefix (first 6 bytes) |
| 10 | 1 | `path_len`: the packet's encoded path_len if it was received **flood**, `0xFF` if received **direct** |
| 11 | 1 | `txt_type` (0 plain, 1 CLI data, 2 signed, 3 CLI command) |
| 12 | 4 | Sender timestamp uint32 LE (sender's clock) |
| 16 | 4 | **Only if `txt_type == 2` (signed)**: 4-byte prefix of the signer's pubkey (`MyMesh.cpp:555`, `BCM.cpp:295`) |
| 16 or 20 | rest | Text, raw bytes to the end of the frame, no NUL, truncated to `MAX_FRAME_SIZE` |

**RESP_CODE_CONTACT_MSG_RECV (0x07, legacy)**: the same layout without bytes 1–3. That is `[0]=07, [1..6] prefix, [7] path_len, [8] txt_type, [9..12] timestamp, [13..] (extra +) text`.

**Worked example**: V3, plain "hi there", SNR +7.25 dB (`0x1D`), received flood over 2 hops, ts 1763000200 (`0x69153F88`):
```
10 1d 00 00 ab cd ef 01 23 45 02 00 88 3f 15 69 68 69 20 74 68 65 72 65
```
The same message in legacy format, received direct:
```
07 ab cd ef 01 23 45 ff 00 88 3f 15 69 68 69 20 74 68 65 72 65
```

**RESP_CODE_CHANNEL_MSG_RECV_V3 (0x11)** (`MyMesh.cpp:558-583`):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x11` |
| 1 | 1 | SNR × 4, int8 |
| 2 | 2 | Reserved, 0, 0 |
| 4 | 1 | `channel_idx`: the first slot whose 32-byte secret matches (`findChannelIdx`, `BCM.cpp:947-952`). 0xFF if none, which cannot normally happen. |
| 5 | 1 | `path_len` (flood: encoded path_len, direct: 0xFF) |
| 6 | 1 | `txt_type` = 0 always |
| 7 | 4 | Timestamp uint32 LE (sender clock) |
| 11 | rest | Text. By convention it is `"<sender name>: <message>"`, because senders prefix their name (`BCM.cpp:523`). The firmware does not parse it. |

**RESP_CODE_CHANNEL_MSG_RECV (0x08, legacy)**: `[0]=08, [1] channel_idx, [2] path_len, [3] txt_type, [4..7] ts, [8..] text`.

Example: V3, channel 0, SNR −5.5 (`0xEA`), flood 1 hop, "Bob: hello all":
```
11 ea 00 00 00 01 00 ec 3f 15 69 42 6f 62 3a 20 68 65 6c 6c 6f 20 61 6c 6c
```

The queue can also hold **RESP_CODE_CHANNEL_DATA_RECV (0x1B)**, which is outside the subset: `[0]=1B, [1] snr×4, [2..3] 0, [4] chan, [5] path_len, [6..7] data_type LE, [8] data_len, [9..] data` (`MyMesh.cpp:601-637`).

### 3.8 CMD_SEND_TXT_MSG (0x02) → RESP_CODE_SENT (0x06) / ERR; later PUSH_CODE_SEND_CONFIRMED
`MyMesh.cpp:1132-1177`. Guard: `len >= 14`, so at least 1 text byte.

Request:

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x02` |
| 1 | 1 | `txt_type`: 0 plain, 1 CLI data, 3 CLI command (2 is rejected) |
| 2 | 1 | `attempt` (retry counter; 0 for first send) |
| 3 | 4 | Timestamp uint32 LE (app clock). It is replaced by the radio's `getCurrentTimeUnique()` for CLI types. |
| 7 | 6 | Recipient pubkey prefix (6-byte prefix match, first match wins) |
| 13 | rest | Text, raw. NUL-terminated in place. Max 160 bytes (`MAX_TEXT_LEN`), or 158 bytes if `attempt > 3`. |

Replies:
- Recipient not found: **ERR 02**.
- Found but `txt_type` not in {0, 1, 3}: **ERR 01**.
- Send failed (`MSG_SEND_FAILED`: text too long, or the packet pool is exhausted): **ERR 03** (`TABLE_FULL`). See `BCM.cpp:451-475`.
- Otherwise, `RESP_CODE_SENT` (10 bytes):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x06` |
| 1 | 1 | 1 if sent **flood** (contact `out_path_len == 0xFF`), 0 if direct |
| 2 | 4 | `expected_ack` (raw 4 bytes). It is **0 for CLI types**, which expect no ACK. |
| 6 | 4 | `est_timeout` uint32 LE, milliseconds |

- `expected_ack` = the first 4 bytes of `SHA256(timestamp[4] ‖ (attempt & 3)[1] ‖ text[strlen] ‖ self_pubkey[32])` (`BCM.cpp:456-462`). It is compared as raw bytes against incoming ACKs.
- On-air: if `attempt > 3`, a `00` and the full attempt byte are appended to the payload (`BCM.cpp:465-468`). The ACK hash does not include them.
- Timeout (`MyMesh.cpp:888-896`, `t` = estimated airtime of the packet in ms):
  - flood: `500 + 16·t`
  - direct: `500 + (6·t + 250)·(hop_count + 1)`, where `hop_count = out_path_len & 63`
- On success with a nonzero `expected_ack`, `{millis, ack, contact}` is stored in an **8-entry circular table** (`MyMesh.h:280-287`, `MyMesh.cpp:1160-1165`). Older entries are overwritten, and those messages will never get a SEND_CONFIRMED.
- The firmware itself never retries. Retries (`attempt` 1, 2, …) and timeout handling are app-side. `onSendTimeout()` is a no-op (`MyMesh.cpp:898`).

**PUSH_CODE_SEND_CONFIRMED (0x82)**, 9 bytes, sent when an ACK matching a table entry arrives (`processAck`, `MyMesh.cpp:417-438`):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x82` |
| 1 | 4 | ACK code (same raw bytes as `expected_ack`) |
| 5 | 4 | Round-trip time uint32 LE, ms since the SENT |

- The table entry is cleared after the first match, so the push is sent once even if the ACK arrives repeatedly.
- ACKs can arrive as plain ACK packets (`BCM.cpp:372-383`) or embedded in a returned PATH (`BCM.cpp:361-365`). In the PATH case, `PUSH_CODE_PATH_UPDATED` is pushed first (§4).

Example:
- Request: send "hi" to `abcdef012345…`, plain, attempt 0, ts `0x69154050`: `02 00 00 50 40 15 69 ab cd ef 01 23 45 68 69`
- Reply: `06 01 1a 2b 3c 4d 04 12 00 00` (flood, ack `1a2b3c4d`, timeout 4612 ms)
- Later: `82 1a 2b 3c 4d 4c 09 00 00` (RTT 2380 ms)

### 3.9 CMD_SEND_CHANNEL_TXT_MSG (0x03) → OK / ERR
`MyMesh.cpp:1178-1197`. There is **no length guard**. A frame shorter than 7 bytes yields a negative text length, which is undefined behaviour.

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x03` |
| 1 | 1 | `txt_type`, must be 0 |
| 2 | 1 | `channel_idx` |
| 3 | 4 | Timestamp uint32 LE |
| 7 | rest | Text, raw. Its length is `len-7`. |

Replies:
- `txt_type != 0`: **ERR 01**.
- `channel_idx >= MAX_GROUP_CHANNELS`, **or** the packet could not be created: **ERR 02**.
- Otherwise: **OK** (`00`). The upstream doc wrongly says `RESP_CODE_SENT`.

Details:
- `getChannel` accepts any in-range index, **including empty slots**, which have an all-zero secret (`BCM.cpp:926-932`).
- The radio itself prepends `"<node_name>: "`. The on-air text is truncated so that prefix + text ≤ 160 (`BCM.cpp:518-537`).
- The message is sent flood, scoped with the default scope key if one is set (`MyMesh.cpp:514-525`).
- Sent channel messages are not echoed back or queued, and no ACK exists for channel messages.

### 3.10 CMD_GET_CHANNEL (0x1F) → RESP_CODE_CHANNEL_INFO (0x12) / ERR 02
`MyMesh.cpp:1752-1766`. Guard: `len >= 2`.

Request: `1F <idx>`. If `idx >= MAX_GROUP_CHANNELS`, the reply is **ERR 02**.

Reply (50 bytes):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x12` |
| 1 | 1 | `channel_idx` |
| 2 | 32 | Name. This uses **`strcpy`**: NUL-terminated, but the bytes after the NUL are **stale `out_frame` contents, not zero-padded**. Parse up to the first NUL. |
| 34 | 16 | Secret, the first 16 bytes. "Only 128-bit supported". |

- Empty or unconfigured slots return successfully with an empty name and an all-zero secret (`channels[]` is memset at construction, `BCM.cpp:87`).
- At boot, slot 0 is `"Public"` with PSK base64 `izOH6cXN6mrJ5e26oRXNcg==` = `8b3387e9c5cdea6ac9e5edbaa115cd72` (`MyMesh.cpp:114, 1002`). Saved channels are loaded afterwards and can overwrite it (`MyMesh.cpp:1003`).

Channel record in RAM: `ChannelDetails { GroupChannel channel {hash[1], secret[32]}; char name[32]; }` (`ChannelDetails.h:6-9`, `Mesh.h:7-11`). The channel hash is the first byte of `SHA256(secret[0..15])` for 128-bit keys, or of `SHA256(secret[0..31])` if bytes 16..31 are non-zero (`BCM.cpp:933-946`).

### 3.11 CMD_SET_CHANNEL (0x20) → OK / ERR
`MyMesh.cpp:1767-1780`.

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x20` |
| 1 | 1 | `channel_idx` |
| 2 | 32 | Name. Read with `StrHelper::strncpy(…, 32)`: copies up to the first NUL, at most 31 chars, then NUL-terminates. |
| 34 | 16 | Secret (128-bit) |

How length is handled:
- `len >= 66` (a 32-byte secret): **ERR 01**, "not supported (yet)". This branch is checked first.
- `50 <= len < 66`: accepted.
- `len < 50`: falls through, **ERR 01**.

Behaviour:
- The 32-byte secret buffer is zeroed, then the 16 bytes are copied in, and the hash is computed over 16 bytes.
- `setChannel` fails only when `idx >= MAX_GROUP_CHANNELS`, which gives **ERR 02**. On success, all channels are saved to flash and the reply is **OK**.
- There is no delete command. Inferred: writing an empty name effectively disables a slot for receive, because `searchChannelsByHash` skips slots whose name is empty (`BCM.cpp:401`). A slot with a name and a zero secret would receive null-key traffic.

### 3.12 CMD_SEND_SELF_ADVERT (0x07) → OK / ERR 03
`MyMesh.cpp:1297-1316`.
- Request: `07` or `07 <mode>`.
  - `mode == 1`: **flood**, scoped by the default flood scope key; the null key means unscoped (`MyMesh.cpp:491-500`).
  - Anything else, or absent: **zero-hop** (`sendZeroHop`).
- The advert includes lat/lon only if `advert_loc_policy != ADVERT_LOC_NONE` (`MyMesh.cpp:1299-1303`). The name is truncated to fit 32 bytes of app_data on a UTF-8 boundary (`AdvertDataHelpers.cpp:20-27`).
- Replies **OK**, or **ERR 03** if no packet could be allocated.

### 3.13 CMD_SET_DEVICE_TIME (0x06) / CMD_GET_DEVICE_TIME (0x05)
- **SET** (`MyMesh.cpp:1287-1296`): guard `len >= 5`. `[1..4]` = epoch seconds, uint32 LE.
  - `secs >= current RTC time`: the clock is set and the reply is **OK**.
  - **Earlier than now**: **ERR 06** (`ILLEGAL_ARG`). The clock can never go backwards.
  - At boot, the RTC is bootstrapped to `max(contact.lastmod)+1` (`BCM.cpp:60-70`, `MyMesh.cpp:1001`).
- **GET** (`MyMesh.cpp:1281-1286`): no guard. Reply: `09 <now:uint32 LE>` (5 bytes).

### 3.14 CMD_GET_BATT_AND_STORAGE (0x14) → RESP_CODE_BATT_AND_STORAGE (0x0C)
`MyMesh.cpp:1517-1527`. No guard. Reply (11 bytes):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x0C` |
| 1 | 2 | Battery millivolts, uint16 LE |
| 3 | 4 | Storage used, KiB, uint32 LE (ESP32: `SPIFFS.usedBytes()/1024`, `DataStore.cpp:103-105`) |
| 7 | 4 | Storage total, KiB, uint32 LE (`DataStore.cpp:121-123`) |

### 3.15 CMD_SET_ADVERT_NAME (0x08) → OK
`MyMesh.cpp:1259-1265`. Guard: `len >= 2`.
- `[1..len-1]` = the name, raw bytes. It is truncated to **31 bytes** (`sizeof(node_name)-1`) with no UTF-8 awareness, then NUL-terminated.
- Prefs are saved and the reply is always **OK**.
- The BLE device name changes only after a reboot (§1.4).

### 3.16 CMD_SET_ADVERT_LATLON (0x0E) → OK / ERR 06
`MyMesh.cpp:1266-1280`. Guard: `len >= 9`.
- `[1..4]` lat int32 LE ×1e6, `[5..8]` lon int32 LE ×1e6.
- Optional `[9..12]` alt int32 LE. It is read only if `len >= 13` and then **ignored** ("FUTURE").
- If `|lat| <= 90e6` and `|lon| <= 180e6`: stored and saved, reply **OK**. Otherwise **ERR 06**.

---

## 4. Unsolicited pushes during normal operation

| Push | Layout | When | Cite |
|---|---|---|---|
| `PUSH_CODE_MSG_WAITING` 0x83 | `83` (1 byte) | Each time a frame is added to the offline queue (contact msg, channel msg, channel data), **only if connected at that moment**. No push is sent on (re)connect for messages already queued. | `MyMesh.cpp:469-473, 585-589, 629-633` |
| `PUSH_CODE_ADVERT` 0x80 | `80 <pubkey:32>` (33 bytes) | An advert from a contact that is **already in the table, or was just auto-added**. In `onAdvertRecv`, `is_new` stays `false` on the auto-add path. The contact's `lastmod` is bumped, so a later `GET_CONTACTS since` picks it up. | `BCM.cpp:156-200`, `MyMesh.cpp:362-366` |
| `PUSH_CODE_NEW_ADVERT` 0x8A | Full contact record (§3.3), 148 bytes | An advert from an unknown node that was **not** added: manual-add mode with this type not auto-added, over the auto-add hop limit, or the table is full (then also `CONTACTS_FULL`). The record has `out_path_len=0xFF` and `lastmod=now`. | `BCM.cpp:158-182`, `MyMesh.cpp:358-361` |
| `PUSH_CODE_PATH_UPDATED` 0x81 | `81 <pubkey:32>` (33 bytes) | A contact sent us a returned path (PATH packet). Typically this follows our flood message or their flood reply. `out_path`/`out_path_len` and `lastmod=now` are updated. Written even if no app is connected (dropped by transport). | `BCM.cpp:353-360`, `MyMesh.cpp:409-415` |
| `PUSH_CODE_SEND_CONFIRMED` 0x82 | §3.8 (9 bytes) | A matching ACK arrived | `MyMesh.cpp:424-435` |
| `PUSH_CODE_LOG_RX_DATA` 0x88 | `88 <snr×4:int8> <rssi:int8> <raw LoRa packet bytes…>` | **Every** received radio packet, before parsing, if connected and `len+3 <= 176`. This is the highest-volume push. | `MyMesh.cpp:291-302`, `src/Dispatcher.cpp:196-199` |
| `PUSH_CODE_CONTACT_DELETED` 0x8F | `8F <pubkey:32>` | The oldest non-favourite was overwritten to make room (overwrite-oldest mode) | `MyMesh.cpp:342-349`, `BCM.cpp:90-102` |
| `PUSH_CODE_CONTACTS_FULL` 0x90 | `90` | A new advert could not be stored | `MyMesh.cpp:351-356`, `BCM.cpp:174-181` |

Other pushes, which are not part of normal chat:
- `RAW_DATA` 0x84: `84 snr rssi FF payload…`
- `LOGIN_SUCCESS`/`FAIL` 0x85/0x86
- `STATUS_RESPONSE` 0x87
- `TRACE_DATA` 0x89
- `TELEMETRY_RESPONSE` 0x8B
- `BINARY_RESPONSE` 0x8C. Note that it is also pushed for **any unhandled response** from a contact: `8C 00 <data…>` (`MyMesh.cpp:761-775`).
- `PATH_DISCOVERY_RESPONSE` 0x8D
- `CONTROL_DATA` 0x8E

All are defined at `MyMesh.cpp:690-886`.

Inbound DM handling detail, which matters for tests: a received plain DM updates `from.lastmod` (`BCM.cpp:240`) and is ACKed automatically by the radio (`BCM.cpp:243-257`). The app does nothing for ACKs. If the DM came by flood, the radio returns a PATH that carries the ACK.

---

## 5. Connection sequence and firmware state

### 5.1 Order the app sends at connect
The firmware tags both of these "sent when app establishes connection" (`MyMesh.cpp:1056, 1077`).
- The firmware imposes **no ordering requirement**: no command is rejected for "not started".
- `DEVICE_QUERY` only matters because it sets `app_target_ver`, which affects the format of messages **queued afterwards**.
- `APP_START` only matters because it aborts a stale contacts stream.

The sequence below comes from the upstream doc (`docs/companion_protocol.md:74-81`). It is inferred to match the official app, since the app source is not in this repo.
1. Enable notifications on TX. This needs an encrypted, bonded link; the first access triggers pairing.
2. `APP_START` → `SELF_INFO`
3. `DEVICE_QUERY <ver>` → `DEVICE_INFO`. Read `max_channels` from byte 3 and `max_contacts/2` from byte 2.
4. `SET_DEVICE_TIME <now>` → `OK`, or `ERR 06` if the radio clock is ahead
5. `GET_CONTACTS [since]` → `CONTACTS_START`, `CONTACT`×k, `END_OF_CONTACTS`
6. `GET_CHANNEL i` for `i = 0..max_channels-1`
7. `SYNC_NEXT_MESSAGE`, repeated until `NO_MORE_MESSAGES`. Inferred: the app also does this on every `MSG_WAITING`.
8. Then react to pushes.

### 5.2 State the firmware keeps
**Nothing is per-connection.** All of the following lives in the global `MyMesh` and survives BLE disconnect and reconnect. All of it is lost on reboot unless noted.

| State | Set / reset | Cite |
|---|---|---|
| `app_target_ver` (u8) | 0 at boot. Set by every `DEVICE_QUERY`. Never reset on disconnect. | `MyMesh.h:260`, `MyMesh.cpp:907, 1057` |
| Contacts stream: `_iter`, `_iter_started`, `_iter_filter_since`, `_most_recent_lastmod` | `GET_CONTACTS` starts it. It ends at EOF or on `APP_START`. | `MyMesh.h:251-255`, `MyMesh.cpp:1083, 1238-1258, 2392-2409` |
| Offline queue | See §6 | `MyMesh.h:271-278` |
| Expected-ACK table (8, circular) | `SEND_TXT_MSG` | `MyMesh.h:280-287` |
| `pending_login/status/telemetry/discovery/req` | Request tags for non-subset commands | `MyMesh.h:244-247` |
| `send_scope`, `send_unscoped` | Flood scope (non-subset) | `MyMesh.h:257, 265` |
| Contacts (`lastmod` per contact, by **radio** clock) | Persisted via a lazy write 5 s after a change (`LAZY_CONTACTS_WRITE_DELAY`) | `MyMesh.cpp:112, 2429-2433` |
| Channels, prefs (name, lat/lon, PIN, …) | Persisted immediately on SET_* | `MyMesh.cpp:197-202, 239` |
| BLE transport queues | **Cleared** on disconnect and on enable | `SBI.cpp:133-136, 219-220, 142` |

The "contacts since" watermark is **app-side**: the app remembers the `END_OF_CONTACTS` value and sends it back as `since`. The firmware keeps no per-app watermark.

---

## 6. Offline message queue
- **Size**: `OFFLINE_QUEUE_SIZE`, default **16** (`MyMesh.h:61-63`). Builds override it; for example, Heltec v3 BLE uses 256 (`variants/heltec_v3/platformio.ini:170`). Each entry is `{u8 len; u8 buf[176]}` (`MyMesh.h:271-278`). It lives in RAM, so **it does not survive a reboot**.
- **What is queued** (fully formatted reply frames):
  - Every received contact text message: plain, CLI data, signed, and CLI command when the contact lacks the remote-CLI flag (`MyMesh.cpp:527-556`).
  - Every channel text message on a configured channel (`MyMesh.cpp:558-599`).
  - Every channel datagram (`MyMesh.cpp:601-637`).
  - These are queued **whether or not an app is connected**.
- **Order**: FIFO. `SYNC_NEXT_MESSAGE` pops the head (`MyMesh.cpp:248-260`).
- **Overflow** (`MyMesh.cpp:224-246`): when full, the **oldest channel frame** (code 0x08, 0x11, or 0x1B) is removed by shifting, and the new frame is appended at the tail. If the queue holds **no** channel frames, the **new frame is dropped**: a full queue of DMs keeps the old DMs and loses the new one. There is no notification of the loss.
- **MSG_WAITING**: one `83` push per enqueue, only if `_serial->isConnected()` at that moment. Since `MultiSerialInterface` is used, that means any interface (`MSI.h:117-132`).
  - Nothing is pushed at reconnect, so the app must poll `SYNC_NEXT_MESSAGE` after connecting.
  - The push can be lost if the BLE outbound queue (4 frames) is full.

---

## 7. Quirks worth host tests
1. Too-short frames for guarded commands give `01 01`, not `ILLEGAL_ARG`. Examples: `DEVICE_QUERY` of 1 byte, `APP_START` < 8, `SEND_TXT_MSG` < 14, `RESET_PATH` < 33, `SET_DEVICE_TIME` < 5, `SET_ADVERT_LATLON` < 9, `SET_CHANNEL` < 50 or ≥ 66, `GET_CHANNEL` < 2, `ADD_UPDATE_CONTACT` < 36, `SET_ADVERT_NAME` < 2.
2. Unguarded commands read stale buffer bytes when the frame is short: `REMOVE_CONTACT`, `SEND_CHANNEL_TXT_MSG`, and the `ADD_UPDATE_CONTACT` body. A reimplementation should treat these as `ILLEGAL_ARG` or zero-fill, deliberately, and document the choice.
3. `GET_CONTACTS` while a stream is running gives `01 04`. `APP_START` cancels the stream.
4. `END_OF_CONTACTS` carries 0 when the filter matched nothing. The `since` comparison is strictly greater-than.
5. `SET_DEVICE_TIME` going backwards gives `01 06`. Equal time is accepted.
6. The `GET_CHANNEL` name field is not zero-padded after the NUL. The contact-record name *is* (strzcpy).
7. `SEND_CHANNEL_TXT_MSG` to an empty in-range slot returns `00`, and the message is sent with an all-zero key.
8. Message frames are versioned at queue time, not at sync time.
9. `SENT[1]` is 1 for flood and 0 for direct. For CLI txt types, `expected_ack` is 0.
10. The DEVICE_INFO PIN field is the persisted pref (often 0), not the active PIN.

---

## 8. Where ours differs (lib/companion, M6 and M7)

Upstream's behaviour above is what the app was written against. Ours answers protocol 14, as upstream at our pin (M7, Q421), keeps the frames identical, and differs only where the device's own rules (M6, Q320–Q327; M7, Q420–Q441, Q460–Q480 and Q481–Q490) or a quirk call for it. `test/test_companion` checks each point.

| Upstream | Ours | Why |
|---|---|---|
| DEVICE_INFO's PIN: the saved one, often 0 | Always 0 | The PIN is random, shown on the device, never set from the app (Q322). |
| The app's contacts: its own table, auto-add configurable | The node list (24), every node heard (Q326); `manual_add_contacts` 0 | One node, two screens (Q320). |
| ADD_UPDATE_CONTACT: adds a contact or replaces every field of one | For a node in the list, only its flags (offset 34, bits 0–4: the favourite and the four permissions) are taken, `00`; bits 5–7 are ignored; the same flags (another change) or an unknown key: `01 01`. A device without permissions yet takes the favourite alone | The node list is the contacts (Q326); a favourite stays on it when it's full, as upstream's (Q336); the permissions are what the node may ask of this device (Q422). |
| Telemetry modes: three settings, SELF_INFO byte 46, set by SET_OTHER_PARAMS, which stores whatever it is sent and always answers `00` (it reads byte 1 even from a 1-byte frame) | Fixed: byte 46 is `0x05` (base and location by each node's flags, environment never). SET_OTHER_PARAMS is `00` only when every byte it carries is what SELF_INFO says (manual add 0, modes `0x05`, the position policy as the device's, multi-acks 0), `01 01` otherwise, and for `26` alone | No new Settings rows (Q423). |
| SET_AUTOADD_CONFIG: stored, always `00` (byte 1 read even from a 1-byte frame) | `00` only for `3A 1F` or `3A 1F 00`, what GET answers; `01 01` otherwise, and for `3A` alone | The device adds every node heard and overwrites the oldest non-favourite (Q326, Q437). |
| SET_PATH_HASH_MODE (`3D 00 <mode>`): saved in the prefs, DEVICE_INFO byte 81 says it | As upstream (`01 06` for 3 and up, `01 01` for another form): the device's mode for the floods it starts, kept by the Mesh Service; DEVICE_INFO byte 81 says the mode set from the app since the start (0 before) | M7 step 3 (Q490), reversing Q440. Until then `01 01`. |
| SEND_RAW_PACKET (`41 <priority> <packet>`): a packet free first (`01 03`), then `tryParsePacket` (`01 06`), which reads the transport codes and path length past a short packet | Parsed first, as `tryParsePacket` does, and a packet too short for its transport codes or path length doesn't parse (`01 06`); then sent by the device under the airtime cap, `01 03` when it can't go. The priority is the device's | M7 step 3 (Q490), reversing Q440: arbitrary bytes on the air, but within the cap and only a packet that parses. |
| SEND_RAW_DATA (`19 <path_len> <path> <payload>`): direct by the path, `01 01` for flood or a path length not valid, `01 06` for a payload under 4 bytes, `01 03` with no packet; a direct `RAW_CUSTOM` heard is pushed `84 <SNR×4> <RSSI> FF <payload>` while connected | The same, sent under the airtime cap (`01 03` when it can't go); `84` likewise, never queued, dropped when longer than a frame | M7 step 3 (Q490). |
| SHARE_CONTACT (`10 <key 32>`, the key read unguarded), EXPORT_CONTACT (`11 [<key 32>]`): answered at once from the advert kept per contact (`/bl/<key>`) | The same answers, but a node's advert is read back from its line on the card first: the answer comes when it is read (`00`, `0B <advert>` or the error), and meanwhile what the app sends waits behind it, as for the node list (at most 4, a fifth `01 04`); a disconnect drops it. The device's own export is made at once. A share shorter than its key: `01 02`. Both, and IMPORT_CONTACT, wait for the node list after a start | M7 step 3 (Q481): nothing more in RAM. Quirk 2. |
| EXPORT_CONTACT of an advert over 175 bytes (one that came over many hops keeps its path): `writeFrame` drops it, and the app waits for nothing | `01 03` | M7 step 3: an answer rather than the app's timeout. |
| IMPORT_CONTACT (`12 <advert>`, more than 98 bytes): `00` at once, the signature checked as it loops back | The same; `01 06` when the device won't take it (not an advert, no packet) | M7 step 3 (Q481). |
| SET_RADIO_PARAMS (`0B <kHz 4> <Hz 4> <sf> <cr> [<repeat>]`, no guard), SET_RADIO_TX_POWER (`0C <dBm>`, no guard): saved and applied at once | Upstream's checks in its order (client repeat on: `01 06`, as the device doesn't repeat, Q438; then the ranges, and -9 to SELF_INFO's most for the power), then the device's: Settings' rules. A frame too short for its fields: `01 06`. Settings have no radio row (one preset, M4 Q292; +22 dBm, M5 Q315), so the device takes only the values it uses (`00`, nothing changes) and refuses any other, `01 06` | M7 step 3 (Q482), changing Q323 for the radio. Quirk 2. |
| SET_TUNING_PARAMS: stored, always `00`, no guard and no range | `01 01`; GET_TUNING_PARAMS answers what the device uses: no receive delay, and its cap's airtime factor (`17 00 00 00 00 28 23 00 00`, 9.0 at 10%) | Its airtime factor could lift the airtime cap (Q482, M5 Q305). |
| SET_ADVERT_LATLON (`0E <lat 4> <lon 4> [<alt 4>]`): stored as the position adverts carry | Upstream's guard (9 bytes) and ranges, then the device's: Settings keep no position of their own (Mesh position says how much of the GNSS fix adverts carry, Q307, Q317), so 0, 0 sets Mesh position to Not sent, and another is `00` only when it is what adverts carry already, once rounded as Settings round it; `01 06` otherwise | M7 step 3 (Q483). |
| REBOOT (`13 "reboot"`, compared past a shorter frame): no reply | The same, a 6-byte match and no reply; `01 01` for anything else, and the device's error from one that won't | M7 step 3 (Q486), as the `reboot` CLI (Q431). |
| FACTORY_RESET (`33 "reset"`, compared past a shorter frame): the file system formatted at once (identity, contacts, channels, prefs), then a reboot; its `00` rarely reaches the app | Asked on the device's screen, Cancel first, 30 s: Erase answers `00`, then erases the mesh's state only (the key, the channels, the passwords kept for rooms and repeaters, Mesh position, the default flood scope, and `/mesh/` on the card: nodes, their permissions, conversations) and restarts; Cancel or no answer is `01 01` and keeps everything. Meanwhile what the app sends waits, as behind an export. Asked again while it is asked: `01 04` | M7 step 3 (Q487): the owner decides on the device; Wi-Fi and the other Apps' settings aren't the phone's to erase. |
| SIGN_START, SIGN_DATA, SIGN_FINISH: 8 KB, malloc'd at START unchecked (a failure crashes at the next DATA) | 2 KB (START says so: `13 00 00 08 00 00`), allocated at START, freed at FINISH, at the next START and when the app goes away; one that can't be had is `01 03`. The errors as upstream: `01 04` without START, `01 03` past 2 KB | M7 step 3 (Q488): the only large allocation, only while signing. |
| EXPORT_PRIVATE_KEY, IMPORT_PRIVATE_KEY: the key, in upstream's default build | `0F` (RESP_CODE_DISABLED), as a build without them; an import under 65 bytes is `01 01` first, as upstream's guard | The key never leaves by Bluetooth (Q306, Q484). |
| SET_DEVICE_PIN | `01 01` | The PIN is random, shown on the device (Q322, Q485). |
| GET_CUSTOM_VARS, SET_CUSTOM_VAR: the board's sensor settings | `gps` only: `15 gps:1` while the GNSS is on in Settings, `gps:0` otherwise; `29 gps:1` and `gps:0` switch it as Settings does. Any other name or value: `01 06` | M7 step 3 (Q489). |
| SET_FLOOD_SCOPE_KEY, SET_DEFAULT_FLOOD_SCOPE: floods are scoped by them | Stored and answered as upstream (the default by the device, on flash; the override and "unscoped" until the Bluetooth session ends), but every flood goes unscoped. GET_DEFAULT_FLOOD_SCOPE's name is zero-padded | Scoping for real is a later step (Q439). Upstream's name keeps the stale tail of a longer one. |
| SEND_CHANNEL_DATA: the path and data type read past a short frame | `01 06` when the frame doesn't hold them, checked after the path length and before the channel | Quirk 2. |
| RUN_CLI_COMMAND: upstream's `handleCommand`, the radio settings included | The device's own commands: the read-only set, `set name`, the time zone and `reboot` (Q431); `01 01` from a device without them | Settings stays the place for the radio, Wi-Fi, the PIN and the key. |
| Commands are answered at once: the contacts are loaded at boot, before the app can connect | After a start, the commands that name or list nodes (2, 4, 9, 13, 15, 16, 17, 18, 26, 27, 30, 39, 42, 50, 52, 57; a trace, 36, names none) wait until the node list is read back from the card, and every command behind one waits too; at most 4 wait, a fifth is `01 04`. A disconnect drops them | So GET_CONTACT_BY_KEY doesn't answer "not found" for a node the card holds (Q441). The app sends one command and waits for its reply. |
| SET_ADVERT_NAME: the first 31 bytes, whatever they end on; always `00` | The first 31 bytes, ending before a NUL and on a whole UTF-8 character, kept by Settings' rules (as the console's `set name`); `01 06` when nothing is left or Settings refuses it | The mesh name, from the app as from the device console (Q443). |
| REMOVE_CONTACT, SEND_CHANNEL_TXT_MSG shorter than their fields: read past the frame | `01 06` (illegal argument) | Quirk 2: refused rather than read from stale bytes. |
| SEND_TXT_MSG: `txt_type` 0, 1 or 3; the app retries plain text with `attempt` 1, 2…, and a text over 158 bytes is refused from attempt 4 | `txt_type` 0, 1 or 3 too (2 or 4 and up: `01 01`, before the recipient is looked up). Plain text: a retry (same contact prefix, same timestamp) gets the first SENT again and nothing is sent, and 160 bytes whatever the attempt. CLI (1, 3) as upstream: each is sent anew, SENT's code 0 | Our node makes its own 3 attempts (M5, Q311), and SEND_CONFIRMED carries the attempt-0 ACK code the first SENT gave; it appends no attempt byte. A command goes with the device's clock, so a resend is a new command (Q427). |
| SENT's timeout: one attempt's | The device's, for all its attempts, for plain text | So the app doesn't retry while the node still is. |
| SET_DEVICE_TIME: never backwards | The device decides | The phone's time is a clock among GNSS and Wi-Fi time (Q325). |
| Message frames made when a message arrives, in the app version of that moment | Made when the app syncs it, in the version it last gave | Quirk 8: a message received before the first DEVICE_QUERY still reaches a V3 app as V3. |
| Offline queue full: the oldest channel message goes, or the new one if all are private | The oldest goes, whatever it is | Q327. |
| GET_CHANNEL's name: stale bytes after the NUL | Zero-padded | Quirk 6. |
| Channel slots: 8 fixed slots; SET_CHANNEL writes one, an emptied slot stays empty | The same 8 slots, each bound by name to a channel of the device's list (`SlotMap`): a channel keeps its slot while it stays, one leaving (from the app, the Mesh App or the console) empties its slot only, a channel added on the device takes the first empty slot. SET_CHANNEL with a name puts that channel in the slot; slot 0 is Public's, and SET_CHANNEL to it with another channel is `01 06`. Bindings last while Bluetooth runs, so a queued message keeps its slot | The device keeps its list without gaps; slot i used to be its i-th channel, and a channel leaving moved the later ones down a slot under the app: a post to the slot it showed went out on the next channel (re-check of 2026-11-19, item 10). |
| GET_CONTACT_BY_KEY (`MyMesh.cpp:1371-1378`, `1E <key 32>` → the contact record or ERR 02): no length check, a short frame reads stale bytes | ERR 02 under 33 bytes | Quirk 2. Asked by app v1.51.1 for a contact it shows (M6 step 4). |
| GET_ADVERT_PATH (`MyMesh.cpp:1893-1912`, `2A <reserved> <key 32>`, matched on 7 bytes → `16 <heard utc 4> <path_len> <path>`): a table of the last 16 adverts heard, by upstream's clock | Every node in the list whose advert was heard since the start, with our clock's time (0 while unknown); none from the card | The node list is the contacts (Q326); a path isn't kept on the card. |
| SEND_LOGIN (`MyMesh.cpp:1577-1597`): any contact, a repeater's admin login too; the password as sent | Any node in the list too, a room, a repeater or a sensor (M7 step 2, Q462): `01 02` for a node not in the list, `01 04` for a chat node or while Mesh is Listening; the password the node says yes to is kept on the device (Q341, Q463). The protocol only passes the login on: what the device refuses, it refuses | Rooms as a client were M6's step 5 (Q339); a repeater's administration is M7's step 2. |
| LOGIN_SUCCESS: the newer form, with the server's time, ACL permissions and firmware level, or the older 8-byte one for a server that answers `"OK"` | Always the newer 14-byte form, `85 <is admin> <key 6> <the server's clock 4> <ACL permissions> <firmware level>`, rooms too; an old server's answer has clock and level 0. A refusal by answer: `86 00 <key 6>`, as upstream | Up to M7 step 1, the older form, `85 <permissions> <key 6>`; the app's admin screens want the newer one (Q464). |
| HAS_CONNECTION, LOGOUT: upstream's keep-alive connections | Whether the node let us in since the mesh started, as the device says; logging out forgets that here only | Upstream's companion no longer sends keep-alives; the room or repeater keeps its own list. |
| A contacts list survives a disconnect | It ends with the connection | The next connection asks again. |
| A login or request to a repeater whenever asked, with the companion's clock, whatever it is | Without real time (GNSS, Wi-Fi or the phone's), a login or request to a repeater or a sensor is refused on the device: `01 04` (M7 step 2) | The repeater would drop it as a replay: its timestamp must be newer than the last one it saw from us (Q465). |
| PUSH_CODE_LOG_RX_DATA for every packet heard | The same from M7 step 2: `88 <SNR×4> <RSSI> <the packet as received>`, only while the app is connected, never queued, and not pushed at all over 173 bytes; the link drops what it can't take, as upstream's full queue does. Not sent before | Q480; it was outside Q324 until then. |

---

## CLI and telemetry (for M7)

What upstream's companion firmware does, at the same pin, for the contact permission flags, remote commands (CLI) and telemetry: both as the node the app drives, and as the node another contact addresses. Ours does all of it since M7 step 1 (Q420-Q442), with the differences of section 8: the permissions are kept in the node's line on the card, the device answers a read-only set of commands, and its telemetry is the battery, the chip's temperature and a current GNSS fix only.

Further abbreviations, all at the pin unless stated:

| Short | Path |
|---|---|
| `CRP.cpp` | `src/helpers/CommonRadioPrefs.cpp` |
| `SensorManager.h`, `ESP32Board.h`, `TxtDataHelpers.h` | `src/helpers/…` |
| `EnvSM.cpp` | `src/helpers/sensors/EnvironmentSensorManager.cpp` |
| `Mesh.cpp`, `Utils.cpp` | `src/…` (identical in lib/meshcore_upstream) |
| `repeater/MyMesh.cpp` | `examples/simple_repeater/MyMesh.cpp` |
| `LPP.h`, `LPP.cpp` | `src/CayenneLPP.{h,cpp}` of **electroniccats/CayenneLPP 1.6.1**, the version upstream pins (`library.json:11`, `platformio.ini:27`) |

`BCM.cpp` line numbers are upstream's. Our vendored copy carries three dev-branch fixes (lib/meshcore_upstream/PATCHES.md), so its lines run about 5–7 later, and its CLI reply buffer is already 169 bytes.

**On-air datagrams.** Every on-air payload below is the *plaintext* before encryption. `createDatagram` (`Mesh.cpp:488-510`) sends `dest_hash(1) ‖ src_hash(1) ‖ MAC(2) ‖ AES-128-ECB(plaintext zero-padded to 16)`, the MAC being HMAC-SHA256 over the ciphertext, truncated to 2 bytes (`Utils.cpp:127-145`). Payload types: `REQ 0x00`, `RESPONSE 0x01`, `TXT_MSG 0x02`, `PATH 0x08` (`Packet.h:19-27`). A receiver only gets as far as `onPeerDataRecv` (`BCM.cpp:222-339`) if the sender is in its contacts (the src hash and MAC must match a contact's shared secret). **A node that isn't a contact gets no CLI and no telemetry from it, whatever the flags.**

### Contact flags: what each permission allows

The flags are the **permissions this node gives that contact**: the flags stored on node N for contact X say what X may ask N for. They are local: never sent on air, only stored (`DataStore.cpp:271, 305`) and exchanged with the app in the contact record (byte 34, §3.3) and ADD_UPDATE_CONTACT (§3.4). The app sets them on the contacts of *its own* radio. Inferred: the app's per-contact "telemetry" and "remote admin" toggles write these bits.

| Bit | Accessor (`ContactInfo.h:29-33`) | Allows X to… | Checked at |
|---|---|---|---|
| `0x01` | `isFav()` | Nothing on air. The contact is never evicted when the table is full and overwrite-oldest is on. | `BCM.cpp:93` (only use of the bit) |
| `0x02` | `isTelemBaseAllowed()` | Get this node's base telemetry (battery voltage, MCU temperature), **when `telemetry_mode_base` = 1** | `MyMesh.cpp:643-649` |
| `0x04` | `isTelemLocAllowed()` | Get this node's location in the telemetry, when `telemetry_mode_loc` = 1, and only with base allowed too | `MyMesh.cpp:651-655` |
| `0x08` | `isTelemEnvAllowed()` | Get this node's environment sensors, when `telemetry_mode_env` = 1, and only with base allowed too | `MyMesh.cpp:657-661` |
| `0x10` | `isRemoteCLIAllowed()` | Run CLI commands on this node (`txt_type` 3) | `MyMesh.cpp:541` |

- The telemetry check doesn't call the accessors. It shifts: `cp = contact.flags >> 1` ("LSB used as 'favourite' bit"), so `0x02/0x04/0x08` become `TELEM_PERM_BASE 0x01 / LOCATION 0x02 / ENVIRONMENT 0x04` (`SensorManager.h:6-8`).
- Bits 5–7 are unused and stored as given.

### The app sends a CLI command to another node

**Request**: `CMD_SEND_TXT_MSG` (§3.8) with `txt_type` 1 (CLI data) or 3 (CLI command) (`MyMesh.cpp:1132-1177`, CLI branch `1149-1152`). The same frame as for text. What differs:

| | Plain (0) | CLI (1, 3) |
|---|---|---|
| Timestamp on air | The app's (`[3..6]`) | **The radio's** `getCurrentTimeUnique()` (strictly increasing, `MeshCore.h:119-125`); the app's is ignored, "to avoid tripping replay protection" (`MyMesh.cpp:1150`) |
| Sent by | `sendMessage` | `sendCommandData` (`BCM.cpp:492-516`) |
| Text limit | 160, or 158 if `attempt > 3` | 160, whatever `attempt` |
| `attempt > 3` | `00 <attempt>` appended | Nothing appended (only `attempt & 3` is sent) |
| SENT `[2..5]` | Expected ACK | **0**: no ACK is expected, nothing is added to the ACK table, no SEND_CONFIRMED ever comes |
| SENT `[1]`, `[6..9]` | Flood flag, timeout | The same. The timeout is that of one packet; the reply is the app's to wait for. |

Errors are as for text: unknown prefix `01 02`, `txt_type` 2 or ≥ 4 `01 01`, text > 160 or no packet `01 03`.

**On air**: `TXT_MSG`, flood (scoped, see SET_FLOOD_SCOPE_KEY below) if the contact's `out_path_len` is `0xFF`, otherwise direct by its path. Plaintext:

| Off | Size | Field |
|---|---|---|
| 0 | 4 | Timestamp uint32 LE (the radio's clock) |
| 4 | 1 | `(txt_type << 2) \| (attempt & 3)`: `0x04` for CLI data, `0x0C` for a CLI command, attempt 0 |
| 5 | n | Command text, no NUL (the receiver NUL-terminates; the AES padding is zeros) |

**What the addressed node does with it** depends on its firmware:
- **A companion** (next subsection) runs only `txt_type` 3, and only for a contact with bit `0x10`. `txt_type` 1 is never run: it is queued to its owner's app as CLI data (`BCM.cpp:258-261`, `MyMesh.cpp:533-536`).
- **A repeater, room server or sensor** takes 0, 1 and 3 alike from an **admin** client (logged in with the admin password, `repeater/MyMesh.cpp:702`). It rejects a timestamp older than the client's last (`:709`). A timestamp equal to the last is a retry, answered with nothing (`:710, 735-736`). A `txt_type` 0 command is ACKed, the legacy form (`:717-730`). Inferred: the app sends repeater commands as `txt_type` 1, and 3 to a companion. The app's source isn't in this repo.

**The reply on air** (`BCM.cpp:271-288`; repeater `repeater/MyMesh.cpp:741-756`): `TXT_MSG`, after `CLI_REPLY_DELAY_MILLIS` = 600 ms (`BCM.cpp:12`). It goes direct if the replier has a path to the sender, flood otherwise. **It never goes by PATH return**, so a CLI exchange teaches neither side a path. Plaintext: `<timestamp:4 LE> 04 <reply text>`.
- Flags `0x04` = `TXT_TYPE_CLI_DATA << 2`, attempt 0.
- The timestamp is the replier's `getCurrentTimeUnique()`, plus 1 if it equals the command's ("the two timestamps need to be different, in the CLI view").
- No ACK is asked for or sent.
- An empty reply sends nothing.

**Handed to the app**: at the requester, a `txt_type` 1 message goes to `onCommandDataRecv`, which queues it like a text (`MyMesh.cpp:533-536`). That is `RESP_CODE_CONTACT_MSG_RECV_V3` (§3.7) with **`txt_type` = 1** at `[11]` and the replier's timestamp, plus a `PUSH_CODE_MSG_WAITING` (`83`). No ACK is returned and `lastmod` isn't touched (a plain text sets it, `BCM.cpp:240`). Inferred: the app tells a reply from a message by `txt_type` 1, and matches it to the command by the sender, or by the `xx|` prefix (below).

**Worked example**: the app runs `ver` on Alice (prefix `abcdef012345`), a companion with our node's bit `0x10`, known path:
```
app → radio   02 03 00 88 3f 15 69 ab cd ef 01 23 45 76 65 72          SEND_TXT_MSG, CLI command, "ver" (app ts ignored)
radio → app   06 00 00 00 00 00 f4 0a 00 00                            SENT: direct, ack 0, timeout 2804 ms
on air →      01 41 15 69 0c 76 65 72                                  TXT_MSG plaintext: radio ts 0x69154101, 3<<2|0
on air ←      02 41 15 69 04 76 31 2e 31 38 2e 30 20 28 42 75 69 6c 64 3a 20 31 35 20 4f 63 74 20 32 30 32 36 29
              (Alice's ts 0x69154102, CLI data, "v1.18.0 (Build: 15 Oct 2026)")
radio → app   83
app → radio   0a
radio → app   10 1d 00 00 ab cd ef 01 23 45 ff 01 02 41 15 69 76 31 2e 31 38 2e 30 20 28 42 75 69 6c 64 3a
              20 31 35 20 4f 63 74 20 32 30 32 36 29                   CONTACT_MSG_RECV_V3, direct, txt_type 1
```
If Alice lacked bit `0x10`, the last three lines would not happen. Alice's own app would get `10 <snr> 00 00 <our prefix 6> <path_len> 03 01 41 15 69 76 65 72`, our command as a `txt_type` 3 message.

**CMD_RUN_CLI_COMMAND (0x42, v14+) → RESP_CODE_CLI_REPLY (0x1D)** (`MyMesh.cpp:1118-1131`). This runs a command **on the app's own radio**, nothing on air.
- Guard `len >= 3` (at least 2 text bytes; shorter is `01 01`). Request: `42 <command text, raw>`.
- It calls the same `handleCommand` with `sender_timestamp` 0. Unknown commands reply `"Unknown command"`.
- Reply: `1D <reply text>`, no NUL. Example: `42 76 65 72` → `1d 76 31 2e 31 38 2e 30 20 28 42 75 69 6c 64 3a 20 31 35 20 4f 63 74 20 32 30 32 36 29`.
- Inferred: the app gates it on `FIRMWARE_VER_CODE >= 14`: ours reports 14 since M7 (Q421), and answers it with its own set of commands (Q431).

### A contact sends this node a CLI command

Dispatch (`BCM.cpp:231-289`): `flags = data[4] >> 2`.

| `txt_type` | Sender's bit `0x10` | What happens | ACK |
|---|---|---|---|
| 1 CLI data | any | Queued to the app: `CONTACT_MSG_RECV_V3` with `txt_type` 1 + `83` (`MyMesh.cpp:533-536`). Never run. | none |
| 3 CLI command | set | `handleCommand(text, sender_timestamp, reply)` (`MyMesh.cpp:538-545`). `false` means `"Unknown command"` is appended. The reply is sent as above. **Nothing reaches the app**: the exchange is invisible to the owner. | none |
| 3 CLI command | clear | Queued to the app as a `txt_type` 3 message, `83` pushed. `reply` stays empty, so nothing is sent back (`MyMesh.cpp:546`, `BCM.cpp:271-272`). The sender's app waits in vain. | none |

Other points:
- The companion has **no replay or retry check** of its own. `sender_timestamp` is passed in but nothing at this commit uses it. Only the mesh's seen-packet table drops an identical retransmission. Contrast the repeater's `last_timestamp` (above).
- `markConnectionActive(from)` is called in both cases (keep-alive bookkeeping only).
- The same `handleCommand` serves three callers: a remote command (`MyMesh.cpp:542`), `CMD_RUN_CLI_COMMAND` (`:1125`), and the USB serial "rescue" console (`:2239`). Whatever a handheld lets one of them do, the others can do too, unless the code tells them apart.

**`handleCommand` parsing** (`MyMesh.cpp:2079-2211`):
1. Leading spaces are skipped.
2. **Prefix**: if `strlen > 4` and `command[2] == '|'`, the first 3 bytes (`xx|`) are copied to the start of the reply and stripped from the command. So `a1|ver` → `a1|v1.18.0 (Build: 15 Oct 2026)`, and an unknown `a1|foo` → `a1|Unknown command`.
3. The radio settings are tried first (`CRP.cpp:31-232`); if one is changed, prefs are saved.
4. Then the board's hook (`MeshCore.h:88`, default `false`). Some boards add commands: Heltec V4 `get/set radio.fem.rxgain`, others in `variants/*/…Board.h` (StationG3, TBeam1W, T096, HeltecTrackerV2, WioTrackerL1).
5. Then the companion's own commands.

Matching is exact (`strcmp`) for `get …` and by prefix (`memcmp`) for `set … `, except `get tx`, which also matches `get tx <anything>`.

**Commands a companion answers at this commit** (ESP32 BLE build, no `ENABLE_WIFI_INTERFACE`). Replies are the exact strings; `%s`/`%d` are values.

| Command | Reply | Effect |
|---|---|---|
| `reboot` | none (doesn't return) | `board.reboot()` |
| `poweroff`, `shutdown` | none | `board.powerOff()` (ESP32: deep sleep) |
| `set name <name>` | `OK` / `Error, bad chars` | `node_name` (31 bytes), saved; the BLE name follows at the next boot |
| `get name` | `> <name>` | |
| `set pin <n>` | `> pin is now %06d` | `ble_pin = atoi(n)`, saved, **no range check** (CMD_SET_DEVICE_PIN has one) |
| `board` | Manufacturer name | |
| `ver` | `v1.18.0 (Build: 15 Oct 2026)` | |
| `get tz.offset` | `> %d` | |
| `set tz.offset <h>` | `OK` / `Error, must be from -12 to +14` | Saved |
| `get radio` | `> <freq>,<bw>,<sf>,<cr>` | |
| `set radio <f>,<bw>,<sf>,<cr>` | `OK - reboot to apply` / `Error, invalid radio params` | Saved. Accepts 150–2500 MHz, 7–500 kHz, SF 5–12, CR 5–8. |
| `get freq` | `> <freq>` | |
| `get af` / `set af <x>` | `> %s` / `OK`, `ERROR: af must be 0-9` | Airtime factor |
| `get dutycycle` / `set dutycycle <pct>` | `> %d.%d%` / `OK - %d.%d%`, `ERROR: dutycycle must be 1-100` | Sets af = 100/pct − 1 |
| `get int.thresh` / `set int.thresh <n>` | `> %d` / `OK` | Interference threshold |
| `get cad` / `set cad on\|off` | `> on\|off` / `OK` | |
| `get radio.rxgain` / `set radio.rxgain on\|off` | `> on\|off` / `OK`, `Error: unsupported` | Applied at once |
| `get tx` / `set tx <dBm>` | `> %d` / `OK` | **Applied at once** (`radio_driver.setTxPower`). No range check beyond `uint8_t`. |
| `get rxdelay` / `set rxdelay <x>` | `> %s` / `OK`, `Error, must be 0-20` | |
| `get agc.reset.interval` / `set agc.reset.interval <s>` | `> %d` / `OK - interval rounded to %d` | |
| `get path.hash.mode` / `set path.hash.mode <0-2>` | `> %d` / `OK`, `Error, must be 0,1, or 2` | |
| `get multi.acks` / `set multi.acks <n>` | `> %d` / `OK` | |
| `get txdelay` / `set txdelay <x>` | `> %s` / `OK`, `Error, must be 0-2` | |
| `get direct.txdelay` / `set direct.txdelay <x>` | `> %s` / `OK`, `Error, must be 0-2` | |
| anything else | `Unknown command` | |

With `ENABLE_WIFI_INTERFACE` (Wi-Fi companion builds) there are also these, `MyMesh.cpp:2132-2182`:
- `set wifi.ssid <s>`, `set wifi.pwd <p>`, `set wifi.clear`, `set wifi.enabled <0|1>`
- `get wifi.ssid`, `get wifi.enabled`, `get wifi.status`, `get wifi.ip`
- **`get wifi.pwd`, which replies with the password** to any remote contact holding bit `0x10`.

There is **no** `get status`, `clock`, `advert`, `neighbors`, `password` or `log` on a companion. Those are the repeater's `CommonCLI`.

### Telemetry

**Telemetry modes**: one per kind of data, kept in prefs (`NodePrefs.h:7-9, 26-28`):
- `TELEM_MODE_DENY` 0 (the default).
- `TELEM_MODE_ALLOW_FLAGS` 1: use the contact's bit.
- `TELEM_MODE_ALLOW_ALL` 2: any contact.
- A value of 3 is neither of the tested values, so it acts as deny.

They are packed in SELF_INFO byte 46 as `(env << 4) | (loc << 2) | base` (`MyMesh.cpp:1101-1102`), and set by CMD_SET_OTHER_PARAMS byte 2 (below). For example, base = all, location = per contact, environment = deny gives `0x06`; all per-contact gives `0x15`.

**Permission computed for a request** (`MyMesh.cpp:642-664`):
```
for each kind k in {base 0x01, location 0x02, environment 0x04}:
    mode == 2 → allowed;  mode == 1 → allowed if (contact.flags >> 1) & k;  else denied
permissions &= ~request[1]          // request byte 1 is an inverse mask: 0x00 asks for all, 0xFE for base only
if !(permissions & 0x01) → no reply at all
```
Location and environment are worth nothing without base. A contact refused gets **no response**, not an error: its app times out. A fresh upstream node (all modes 0) answers nobody.

**CMD_SEND_TELEMETRY_REQ (0x27) → RESP_CODE_SENT, later PUSH_CODE_TELEMETRY_RESPONSE** (`MyMesh.cpp:1680-1699`). Guard `len >= 36`; a length of exactly 4 is the self request (below); anything between is `01 01`.

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x27` |
| 1 | 3 | Reserved, ignored |
| 4 | 32 | Contact's full public key (32-byte match; `01 02` if unknown) |

- Reply: `RESP_CODE_SENT` (§3.8 layout) with **`[2..5]` = the request tag**, not an ACK. A send failure is `01 03`.
- `clearPendingReqs()` forgets any pending login, status, telemetry, discovery or binary request (`MyMesh.h:192-194`). Only one is outstanding at a time; a late answer to an older one comes as `PUSH_CODE_BINARY_RESPONSE` (below).

**On air, the request** (`sendRequest(…, REQ_TYPE_GET_TELEMETRY_DATA, …)`, `BCM.cpp:690-715`): `REQ`, flood or direct as for text. Plaintext, 13 bytes:

| Off | Size | Field |
|---|---|---|
| 0 | 4 | Tag: the requester's `getCurrentTimeUnique()`, uint32 LE |
| 4 | 1 | `REQ_TYPE_GET_TELEMETRY_DATA` = `0x03` (`MyMesh.h:76`) |
| 5 | 1 | Inverse permission mask: `0x00` here (all permitted kinds) |
| 6 | 3 | Reserved, 0 |
| 9 | 4 | Random, to make the packet hash unique |

**The answer** (`onContactRequest`, `MyMesh.cpp:639-688`, sent by `BCM.cpp:311-331`):
- Plaintext `RESPONSE`: `<tag:4, the request's bytes 0..3 reflected> <CayenneLPP bytes>`.
- If the request came **flood**, it is sent as a `PATH` return (`createPathReturn`, `Mesh.cpp:448-486`) carrying the response as its extra (type `0x01`). That teaches the requester a path to us.
- Otherwise it goes direct by our path to the requester, or flood if we have none.
- Delay: `SERVER_RESPONSE_DELAY` 300 ms (`BCM.cpp:4-6`).
- Any other request type goes to `_listener->onUnhandledRequest`, which the companion's UI doesn't override (default 0), so **a companion answers no status (0x01) or other request**.

The LPP buffer (`telemetry(MAX_PACKET_PAYLOAD - 4)`, `MyMesh.cpp:902`) is filled in this order:

| # | When | Channel | LPP type | Size | Encoding | Source |
|---|---|---|---|---|---|---|
| 1 | always (base) | 1 (`TELEM_CHANNEL_SELF`) | `0x74` voltage | 2 | uint16 **big-endian**, 0.01 V, truncated | `board.getBattMilliVolts() / 1000.0f` |
| 2 | `permissions & LOCATION` and the board's sensor manager has a GPS | 1 | `0x88` GPS | 9 | lat, lon int24 BE 0.0001°; alt int24 BE 0.01 m; truncated | `sensors.querySensors` (`EnvSM.cpp:684-699`: only while `gps_active`) |
| 3 | `permissions & ENVIRONMENT` | 2, 3, … (one per sensor) | per sensor (e.g. `0x67` temperature, `0x68` humidity, `0x73` pressure) | | | `EnvSM.cpp:691-696` |
| 4 | always (base), if not NaN | 1 | `0x67` temperature | 2 | int16 BE, 0.1 °C | `board.getMCUTemperature()`. ESP32: `temperatureRead()` averaged 4×, **whole degrees** (`ESP32Board.h:58-67`) |

Notes:
- LPP records are `<channel> <type> <value MSB first>` (`LPP.cpp:593-640, 847-873`; types and sizes `LPP.h:32-108`). LPP is **big-endian**, unlike the rest of this protocol.
- Values are `value * multiplier`, truncated, not rounded. A negative value is encoded as two's complement in the field's width.
- **Location needs a sensor manager.** The base `SensorManager::querySensors` adds nothing (`SensorManager.h:19`), so a board without one never sends a position, even to a contact holding `0x04`. The position isn't taken from `SET_ADVERT_LATLON`.
- The MCU temperature is in the base set, not the environment set.
- Inferred: the reply must fit `createDatagram` (`4 + LPP ≤ 167`), or nothing is sent.

**PUSH_CODE_TELEMETRY_RESPONSE (0x8B)** (`MyMesh.cpp:739-749`). Pushed when a response's tag equals `pending_telemetry` and `len > 4`:

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x8B` |
| 1 | 1 | Reserved, 0 |
| 2 | 6 | Responder's pubkey prefix |
| 8 | rest | LPP bytes (the response minus its 4-byte tag; the tag isn't given to the app) |

- A response arriving in a PATH is preceded by `PUSH_CODE_PATH_UPDATED` (`81 <key>`), because the path is stored first (`MyMesh.cpp:779-808` → `BCM.cpp:353-370`).
- A response matching no pending tag is pushed as `8C 00 <whole response, tag included>` (`MyMesh.cpp:761-775`).

**Self telemetry**: `27 00 00 00`, exactly 4 bytes (`MyMesh.cpp:1700-1719`). There's no SENT; the push comes at once: `8B 00 <own prefix 6> <LPP>`, in the order voltage, MCU temperature, then `querySensors(0xFF)`, every kind with no mode check. Inferred: the app uses it for its own device's telemetry page.

**Worked example**: the app asks Alice. Alice's modes are base = 1, location = 1, environment = 0 (her SELF_INFO byte 46 = `0x05`), and she holds us with flags `0x06`, a GPS with a fix and a known path to us. All values are fake: 3950 mV; 12.345678, −7.654321, 100 m; MCU 41 °C; tag `0x69154100`.
```
app → radio   27 00 00 00 ab cd ef 01 23 45 67 89 ab cd ef 01 23 45 67 89
              ab cd ef 01 23 45 67 89 ab cd ef 01 23 45 67 89                   36 bytes
radio → app   06 00 00 41 15 69 f4 0a 00 00                                     SENT: direct, tag, 2804 ms
on air →      00 41 15 69 03 00 00 00 00 5e 1f a2 c7                            REQ plaintext (13)
on air ←      00 41 15 69 01 74 01 8b 01 88 01 e2 40 fe d5 01 00 27 10 01 67 01 9a
              tag | ch1 voltage 395 | ch1 GPS 123456, −76543, 10000 | ch1 temp 410  (RESPONSE plaintext, 23)
radio → app   8b 00 ab cd ef 01 23 45 01 74 01 8b 01 88 01 e2 40 fe d5 01 00 27 10 01 67 01 9a
```
- With flags `0x02` only, or location mode 0, Alice would send `00 41 15 69 01 74 01 8b 01 67 01 9a`.
- With flags `0x00` (and base mode 1) she sends nothing.
- Self request on a board with no sensors: `27 00 00 00` → `8b 00 11 22 33 44 55 66 01 74 01 8b 01 67 01 9a`.

**CMD_SEND_BINARY_REQ (0x32)** (`MyMesh.cpp:1720-1740`) is upstream's general form, "can deprecate [TELEMETRY_REQ], in favour of" it.
- Request: `32 <pubkey 32> <req_data…>`, guard `len >= 34`.
- On air: `REQ` plaintext `<tag 4> <req_data>` (`BCM.cpp:663-688`). With `req_data = 03 00 00 00 00 <4 random>`, it is the telemetry request above.
- The answer comes as `PUSH_CODE_BINARY_RESPONSE`: `8C 00 <tag 4> <LPP>` (`MyMesh.cpp:750-760`). The app matches it to SENT's tag.
- Inferred: which of the two the app uses for telemetry wasn't checked; a node answering the on-air request serves both.

### Other commands around these features

| Command | Frame → reply | Why it matters here |
|---|---|---|
| `CMD_SET_OTHER_PARAMS` (0x26) | `26 <manual_add_contacts> [<telemetry modes> [<advert_loc_policy> [<multi_acks>]]]` → `00` always. **No length guard**: byte 1 is read even from a 1-byte frame. Byte 2 is split into the three 2-bit modes (`MyMesh.cpp:1488-1503`). | The app's telemetry settings write byte 2. Inferred: the app also sends it for the other fields, so a node keeping modes must not take byte 1 or 3 from it blindly. |
| `CMD_GET_ADVERT_PATH` (0x2A) | `2A <reserved> <pubkey 32>`, guard `len >= 34`. Matched on 7 bytes against the last 16 adverts heard → `16 <recv_timestamp u32 LE> <path_len> <path count×size>`, or `01 02` (`MyMesh.cpp:1893-1913`, table `MyMesh.h:82-88, 289-290`) | Already answered by ours (section 8). Inferred: the app uses it to show how a node was heard, not to send CLI or telemetry; `01 02` only costs the display. |
| `CMD_SET_FLOOD_SCOPE_KEY` (0x36, v8+) | `36 00 <key 16>`: scope override set. `36 00` (shorter than 18): override cleared. Both clear "unscoped" and reply `00`. `36 01` (v12+): "send unscoped", `00`. Anything else (`36` alone, `36 02`) is `01 01` (`MyMesh.cpp:1978-1988`). Not saved; reset at boot (`MyMesh.cpp:913-914`). | Every flood to a contact (text, CLI commands and replies, requests, telemetry answers) and to a channel goes through `sendFloodScoped` (`MyMesh.cpp:502-525`). Unscoped if "unscoped"; otherwise with the override key, else the default scope key (CMD_SET_DEFAULT_FLOOD_SCOPE). With a non-null key, `ROUTE_TYPE_TRANSPORT_FLOOD` with `codes[0]` derived from the key. Inferred: with no default scope set, answering `36 00` with `00` and sending unscoped is upstream's behaviour exactly. App v1.51.1 sends it at connect (docs/milestones/M6.md, step 3). |
| `CMD_SEND_PATH_DISCOVERY_REQ` (0x34) | `34 00 <pubkey 32>`, guard `len >= 34` → SENT with the tag (`MyMesh.cpp:1651-1679`). On air: a **telemetry** request, forced flood, mask `0xFE` (base only): plaintext `<tag> 03 fe 00 00 00 <4 random>`. The answer comes back in a PATH; the requester pushes `8D 00 <prefix 6> <out_path_len> <out_path> <in_path_len> <in_path>` and sends no reciprocal path (`MyMesh.cpp:779-806`). | **Path discovery only works on nodes that answer base telemetry to the requester.** A node denying base telemetry is undiscoverable this way. |
| `CMD_GET_CUSTOM_VARS` (0x28) / `CMD_SET_CUSTOM_VAR` (0x29) | `28` → `15 <name:value,…>` from the sensor manager, e.g. `gps:1`. `29 <name>:<value>` → `00` / `01 06` (`MyMesh.cpp:1853-1892`). | Where a board's GPS is switched on, hence whether location telemetry has anything to send. |
| `CMD_SEND_STATUS_REQ` (0x1B) | `1B <pubkey 32>` → SENT; on air `REQ` type `0x01`; answered by repeaters and rooms with `PUSH_CODE_STATUS_RESPONSE` | A companion never answers it (above). |

### Newer upstream

Compared with `dev` at `ae283810` (2026-11-22), `FIRMWARE_VER_CODE` is still 14. The telemetry code (`onContactRequest`, `CMD_SEND_TELEMETRY_REQ`, the self request) and the send paths for CLI text are unchanged. What differs:
- **The CLI reply buffer** in `onPeerDataRecv` is 169 bytes, not 166 (a reply with its `xx|` prefix overran it). We already carry this fix (PATCHES.md).
- **`handleCommand` answers more**:
  - The GPS commands of `CommonGpsPrefs.cpp`: `gps`, `gps on|off|once`, `gps period`, `gps firstfix`, `gps sync`, `gps fix_stats`, `gps guard|fence|ref`, `gps diag`. **`gps fix` replies with the position** (`"> Fix (%d sat): %.6f, %.6f"`) to any contact holding `0x10`.
  - `get/set buzzer`, `get/set ble.name`, `get/set adc.multiplier`.
  - `ui.*` display settings (with a display).
  - `tz.offset` in quarter hours (float).
- **`CMD_SEND_CHANNEL_TXT_MSG`** now has the `len >= 7` guard (quirk 2).

---

## From protocol v10 to v14 (companion-v1.18.0, the latest release when M7 step 1 was designed)

**The latest release was our pin** (2026-11-25; since then companion-v1.19.0, still protocol 14: "For M7 step 2", section 1). Upstream tags each firmware separately (`companion-vX.Y.Z`, `repeater-…`, `room-server-…`). The newest companion release then was **`companion-v1.18.0`**, published 2026-10-15 ("Companion Firmware v1.18.0"). The tag points to commit `81dbae592ffad40b4212bc0b37e82b38da08f4bc`, the same commit as the rest of this file and as lib/meshcore_upstream (GitHub compare: "identical"). It reports **`FIRMWARE_VER_CODE 14`** (`MyMesh.h:7`). So every `MyMesh.cpp:N` citation above is already a citation at the tag, and the frames above are v14's. What this section adds is what changed **between v10 and v14**: ours answered 10 then and implemented only the subset (it answers 14 since M7 step 1, Q421).

Citations without a prefix are at the tag, as in the rest of the file. `v1.14.1 MyMesh.cpp:N` cites `companion-v1.14.1`, the last v10 release. Two more files are cited: `TKS.cpp` is `src/helpers/TransportKeyStore.cpp` at the tag, which **is not vendored in lib/meshcore_upstream**; `repeater/MyMesh.cpp` is as in the CLI section.

### Which release brought which version

`FIRMWARE_VER_CODE` was raised in four commits on `dev`. The releases below are the first tag that carries each bump.

| Ver | Bump commit (date) | First release (date) | What came with it |
|---|---|---|---|
| 10 | – | `companion-v1.14.0` (2026-03-06), `v1.14.1` (2026-03-20) | DEVICE_INFO byte 81 `path_hash_mode`, CMD_SET_PATH_HASH_MODE (61) |
| 11 | `d2fdd6fa` (2026-04-15) | `companion-v1.15.0` (2026-04-19) | Channel datagrams: CMD_SEND_CHANNEL_DATA (62), RESP_CODE_CHANNEL_DATA_RECV (27). A default flood scope: CMD_SET/GET_DEFAULT_FLOOD_SCOPE (63/64), RESP_CODE_DEFAULT_FLOOD_SCOPE (28). |
| 12 | `69793263` (2026-05-07) | `companion-v1.16.0` (2026-06-06) | CMD_SET_FLOOD_SCOPE_KEY's second form, `36 01`: "send unscoped" |
| 13 | `d9df8307` (2026-06-01) | `companion-v1.16.0` | CMD_SEND_ANON_REQ to a node that isn't a contact, through 8 transient contact slots |
| 14 | `afb969cc` (2026-08-21) | `companion-v1.18.0` (2026-10-15) | CMD_RUN_CLI_COMMAND (66) → RESP_CODE_CLI_REPLY (29); `txt_type` 3 (CLI command) sent by SEND_TXT_MSG and run when received |

Also in these releases, with no version bump:
- CMD_SEND_RAW_PACKET (65), `c588540b`, 2026-05-13, first released in v1.16.0.
- `MAX_FRAME_SIZE` went from 172 to 176, "+4 for transport codes (region scoping)", in v1.16.0 (`BSI.h:5`; v1.14.1 had 172). Ours already uses 176.
- The 6-byte on-air ACK (below), in v1.16.0.
- The MCU temperature in telemetry, in v1.17.0.
- The `8C` push for unhandled responses (`b204f9a1`, 2026-09-24), in v1.18.0.
- `companion-v1.17.0`/`v1.17.1` (2026-08-09/14) define the same codes as v1.16.0.

### What the app's version and ours change

**`app_target_ver`** (DEVICE_QUERY byte 1) is tested in one place only, at v10 and at v14 alike: `>= 3` selects the `_V3` message frames (`MyMesh.cpp:443, 561`; `v1.14.1 MyMesh.cpp` the same). No v11–v14 feature looks at it. APP_START's bytes 1–7 are still "reserved" and ignored (`MyMesh.cpp:1076-1117`).

**`FIRMWARE_VER_CODE`** gates nothing in the firmware: every v11–v14 command is answered whatever version the app announces. The version gates are therefore the **app's**, read from DEVICE_INFO byte 1. Inferred: the app's source isn't public. The version comments in the firmware are `// v14+` on 66 and 29 (`MyMesh.cpp:68, 104, 1118`), `// ver 12+` on `36 01` (`:1986`), and `// FIRMWARE_VER_CODE 13+` on ANON_REQ to a non-contact (`:1603`). An app that is told 14 should be expected to send any of these.

### (a) Frames: what changed between v10 and v14

**None of the frames ours already sends changed layout.** At both tags, DEVICE_INFO, SELF_INFO, the contact record, the `_V3` message frames, SENT, SEND_CONFIRMED, CHANNEL_INFO and LOGIN_SUCCESS are built by the same code (the `MyMesh.cpp` diff between the tags touches none of their bytes). v11–v14 **added no field** to DEVICE_INFO or SELF_INFO: DEVICE_INFO stays 82 bytes, with `path_hash_mode` (v10) as its last field.

What changed is the values and meanings below:

| Frame | Change since v10 | Gate | Cite |
|---|---|---|---|
| DEVICE_INFO `[1]` | `14` | – | `MyMesh.h:7` |
| DEVICE_INFO `[80]` | Still "client repeat". It now comes from `repeat.disable_fwd == 0`, and is **off by default** (`setRepeatEn(false)`). The byte means the same. | – | `MyMesh.cpp:1073, 935` |
| `CONTACTS_START` `[1..4]` | The count excludes the 8 transient slots (`getNumContacts() = num_contacts - 8`). The stream starts at slot 8, so a transient contact is never listed. | v13 | `BCM.h:177`, `BCM.cpp:975-984`, `MyMesh.cpp:1250` |
| `CONTACT_MSG_RECV_V3` `[11]` | A new `txt_type` value can arrive: **3**, a CLI command from a contact that lacks our bit `0x10` (CLI section). `txt_type` 1 now arrives without the PATH return v10 sent with it (`v1.14.1 BCM.cpp:232-240`). | v14 | `MyMesh.cpp:538-547`, `BCM.cpp:258-288` |
| `CHANNEL_MSG_RECV_V3` | The same, but a slot with an **empty name** no longer receives (v10 matched null-key traffic to it) | – (mesh layer) | `BCM.cpp:401` |
| `RESP_CODE_CHANNEL_DATA_RECV` (0x1B) | New, queued like a message (below). It counts as a channel frame when the queue overflows. | v11 | `MyMesh.cpp:219-222, 601-637` |
| SEND_CONFIRMED `[1..4]` | Unchanged, 4 bytes. On air, a plain DM's ACK is now **6 bytes**: the 4-byte code, the extended attempt byte, then 1 random byte. A receiver compares only the first 4. | – (mesh layer) | `BCM.cpp:243-257`, `MyMesh.cpp:425` |
| `PUSH_CODE_BINARY_RESPONSE` (0x8C) | Also pushed for a response that matches no pending request (below) | v1.18.0 | `MyMesh.cpp:761-775` |
| Telemetry LPP | The MCU temperature (ch 1, `0x67`) follows the voltage in every telemetry answer, and in the self request | v1.17.0 | `MyMesh.cpp:672-675, 1703-1706` |

### (b) Commands added or changed since v10

The new codes since v10 are only **62, 63, 64, 65 and 66**. **50, 55, 56, 57, 58, 59, 60 and 61 were already defined at v10** (`v1.14.1 MyMesh.cpp:9-68`). They are outside our subset, and are given here because the move to v14 brings them in scope. For each one: where its code lives, then the frames.

#### CMD_SEND_CHANNEL_DATA (62, 0x3E, v11) → OK / ERR
`MyMesh.cpp:1198-1237`, sender `BCM.cpp:539-568`.

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x3E` |
| 1 | 1 | `channel_idx` |
| 2 | 1 | `path_len`: `0xFF` = flood, otherwise an encoded path length (§2.5) |
| 3 | `count*size` | The path, **only if `path_len != 0xFF`** |
| next | 2 | `data_type` uint16 LE. `0x0000` reserved (refused); `0xFFFF` = `DATA_TYPE_DEV`, "for experimenting" (`TxtDataHelpers.h`) |
| next | rest | Payload, at most `MAX_GROUP_DATA_LENGTH` = 184 − 16 − 3 = **165** bytes (`MeshCore.h:21`) |

Checks, in this order:
1. `len < 4`: **ERR 06**.
2. An invalid `path_len` that isn't `0xFF` (hash size 4, or more than 64 bytes): **ERR 06**.
3. `channel_idx` out of range: **ERR 02**. An empty in-range slot is accepted, as for text (quirk 7).
4. `data_type == 0`: **ERR 06**.
5. Payload over 165 bytes: **ERR 06**.
6. No packet: **ERR 03**.
7. Otherwise **OK**.

The path bytes are copied without checking that the frame holds them (quirk 2).

On air: `GRP_DATA` (0x06): `channel hash(1) ‖ MAC(2) ‖ AES(plaintext)`. Plaintext: `<data_type 2 LE> <data_len 1> <data>`, **with no timestamp**, unlike GRP_TXT (`Packet.h:25`, `Mesh.cpp:540-558`). With `0xFF` it floods scoped (`sendFloodScoped(channel)`); otherwise it goes direct by the given path. Nothing is echoed back to the app.

Received (`BCM.cpp:431-448` → `MyMesh.cpp:601-637`):
- It is dropped if the plaintext is under 3 bytes, if `data_len` is more than what follows, or if `data_len > MAX_CHANNEL_DATA_LENGTH` = 176 − 9 = 167 (`MyMesh.cpp:106`).
- Otherwise `RESP_CODE_CHANNEL_DATA_RECV` is queued, and `83` is pushed if connected:

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x1B` |
| 1 | 1 | SNR × 4, int8 |
| 2 | 2 | Reserved, 0 |
| 4 | 1 | `channel_idx` (`findChannelIdx`) |
| 5 | 1 | `path_len`: encoded, if received flood; `0xFF` if direct |
| 6 | 2 | `data_type` uint16 LE |
| 8 | 1 | `data_len` |
| 9 | n | Data |

Worked example: channel 1, flood, `DATA_TYPE_DEV`, payload `68 69`:
```
app → radio   3e 01 ff ff ff 68 69                         SEND_CHANNEL_DATA
radio → app   00
on air        ff ff 02 68 69                               GRP_DATA plaintext (padded to 16, encrypted)
--- the same datagram received by a node with that channel in slot 1, 2 hops, SNR 7.25 ---
radio → app   83
app → radio   0a
radio → app   1b 1d 00 00 01 02 ff ff 02 68 69             CHANNEL_DATA_RECV
```
The direct form, 2 hops by `5a 7c`, is `3e 01 02 5a 7c ff ff 68 69`.

#### CMD_SET_DEFAULT_FLOOD_SCOPE (63, 0x3F, v11) → OK / ERR 06, and CMD_GET_DEFAULT_FLOOD_SCOPE (64, 0x40, v11) → RESP_CODE_DEFAULT_FLOOD_SCOPE (28, 0x1C)
`MyMesh.cpp:1989-2014`. Prefs `default_scope_name[31]`, `default_scope_key[16]` (`NodePrefs.h`), saved.

SET (guard `len >= 1`):

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x3F` |
| 1 | 31 | Scope name, NUL-terminated within the 31 bytes |
| 32 | 16 | Scope key (a `TransportKey`) |

- `len >= 48`: `n = strlen(&frame[1])`. If `1 <= n <= 30`, the name (`strcpy`) and the key are stored, and the reply is **OK**. Otherwise (empty, or no NUL in the 31 bytes) the reply is **ERR 06**. `strlen` isn't bounded: a name without a NUL runs into the key bytes.
- `len < 48`, `3F` alone included: name and key are zeroed ("default scope to null"), and the reply is **OK**.

GET (no guard): `1C` (1 byte) when the name is empty. Otherwise `1C <name 31> <key 16>`, 48 bytes. The name bytes after its NUL are whatever the pref holds (`strcpy` over an older, longer name leaves its tail), so parse up to the first NUL.

What the scope does (`MyMesh.cpp:491-525`). Every flood sent through `sendFloodScoped` (text, CLI, requests, telemetry answers, channel text and data) picks its scope like this:
1. If "unscoped" was asked (`36 01`), it is a plain flood.
2. Otherwise it uses the override key (`36 00 <key>`), or, when that key is null, the default key.
3. A null key gives a plain flood.
4. A non-null key gives `ROUTE_TYPE_TRANSPORT_FLOOD` with `codes[0] = HMAC-SHA256(key, payload_type(1) ‖ payload)`, truncated to 2 bytes (`0000` becomes `0001`, `FFFF` becomes `FFFE`), and `codes[1] = 0` (`TKS.cpp:4-18`).

**New since v10**: `SEND_SELF_ADVERT 07 01` floods with the **default** key (not the override). At v10 it was always unscoped (`MyMesh.cpp:1305-1309`; `v1.14.1 MyMesh.cpp:1133`).

A build may set the default scope: the name is `DEFAULT_FLOOD_SCOPE_NAME`, and the key is the first 16 bytes of `SHA256("#" + name)` (`getAutoKeyFor`, `MyMesh.cpp:969-976`, `TKS.cpp:37-50`). Inferred: the app derives a hashtag region's key the same way.

Worked example: scope "test", key `SHA256("#test")[0..15]`:
```
app → radio   3f 74 65 73 74 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
              9c d8 fc f2 2a 47 33 3b 59 1d 96 a2 b8 48 b7 3f                            48 bytes
radio → app   00
app → radio   40
radio → app   1c 74 65 73 74 00 … 00 9c d8 fc f2 2a 47 33 3b 59 1d 96 a2 b8 48 b7 3f    48 bytes
app → radio   3f                                                                          clears it
radio → app   00
app → radio   40
radio → app   1c
```

#### CMD_SET_FLOOD_SCOPE_KEY (54, 0x36): the `01` form (v12)
`MyMesh.cpp:1978-1988`.
- `36 01` sets `send_unscoped` and replies **OK**: every scoped flood goes unscoped, whatever the keys.
- `36 00 [<key 16>]` clears it again (and sets or clears the override, as before).
- Not saved; reset at boot (`:914`).
- At v10 only the `00` form existed, and `36 01` was `01 01` (`v1.14.1 MyMesh.cpp:1785`).

Example: `36 01` → `00`.

#### CMD_SEND_ANON_REQ (57, 0x39): to a node that isn't a contact (v13)
`MyMesh.cpp:1599-1629`; transient slots `BCM.cpp:72-106, 151-154, 882-890`; never saved: `save_filter`, `MyMesh.cpp:2065-2071`.

Request: `39 <pubkey 32> <data ≥ 1 byte>` (guard `len > 33`).

- **A contact** (full-key match): sent as at v10.
- **Not a contact** (v13+): a transient contact `{key, type ADV_TYPE_NONE, out_path_len 0, lastmod now}` goes into one of the **8 reserved slots** (the oldest by `lastmod`; no `CONTACT_DELETED` push). `out_path_len 0` means **zero-hop direct**: only a node in radio range hears it. If no slot can be had, the reply is **ERR 03**. At v10 any unknown key got **ERR 02** (`v1.14.1 MyMesh.cpp:1440`).
- On air (`BCM.cpp:638-661`): `ANON_REQ` (0x07), `dest_hash(1) ‖ our pubkey(32) ‖ MAC(2) ‖ AES(<tag 4> <data>)`. The tag is our `getCurrentTimeUnique()`.
- Reply: `RESP_CODE_SENT` `06 <flood> <tag 4> <timeout 4>`, or ERR 03 if the send failed. `pending_req = tag`; the answer comes as `8C 00 <tag> …` (below). The answer is decrypted through the transient slot, because `searchPeersByHash` scans every slot (`BCM.cpp:203-211`).
- A later advert from that node clears its transient slot, and the normal add follows (`BCM.cpp:151-154`).

What `data` means is the server's business (`repeater/MyMesh.cpp:55-57, 571-621`):
- `data[0]` = 0 or ≥ 0x20: a login password.
- `data[0]` = `01` regions, `02` owner, `03` basic (clock). Each is followed by `<reply_path_len> <reply_path>`, and is answered only if the request came **direct**.
- The answer is `<tag 4> <server clock 4>`, followed by: for regions, their names; for owner, `"<name>\n<owner>"`; for basic, a features byte (`0x80` forwarding off, `0x01`/`0x03` a UART/ESP-NOW bridge).

Worked example: the basic request to a neighbouring repeater, not a contact. All values are fake:
```
app → radio   39 <key 32> 03 00                            BASIC, reply path: zero hop
radio → app   06 00 05 41 15 69 f4 01 00 00                SENT: direct, tag 0x69154105, 500 ms
radio → app   8c 00 05 41 15 69 10 41 15 69 00             tag, repeater clock 0x69154110, features 0
```

#### CMD_SEND_BINARY_REQ (50, 0x32) → SENT, later PUSH_CODE_BINARY_RESPONSE (0x8C)
`MyMesh.cpp:1720-1740`, `BCM.cpp:663-688`, answer `MyMesh.cpp:750-760`. Unchanged since v10.
- Request: `32 <pubkey 32> <req_data ≥ 1>` (guard `len >= 34`).
- Unknown key: **ERR 02**. `req_data` over 168 bytes, or no packet: **ERR 03**.
- On air: `REQ` plaintext `<tag 4> <req_data>`, flood scoped or direct.
- Reply: SENT with the tag; `clearPendingReqs()`; `pending_req = tag`.
- A RESPONSE whose tag matches, longer than 4 bytes, gives `8C 00 <tag 4> <response after its tag>`. It is preceded by `81 <key>` if the answer came in a PATH.

`req_data[0]` is a request type the **server** defines (`repeater/MyMesh.cpp:46-51`): `01` status, `02` keep-alive, `03` telemetry (the CLI section's layout), `05` ACL, `06` neighbours, `07` owner info. Inferred from meshcore_py `packets.py`: sensors also take `08`/`09` (subscribe/unsubscribe). The answer layouts are the repeater's, not part of this protocol. A companion answers only `03` (CLI section).

Example: a repeater's status: `32 <key 32> 01` → `06 00 <tag 4> <timeout 4>`, later `8c 00 <tag 4> <status bytes…>`.

**The unhandled response** (`MyMesh.cpp:761-775`, v1.18.0): a RESPONSE that matches no pending login, status, telemetry or request, or that has only its tag, is pushed as `8C 00 <the whole response>`. The whole response **starts with its tag**, so the layout is the same as a matched one: `8C 00 <tag 4> <rest>`. It can be just `8C 00 <tag>`. The app tells the two apart only by whether it knows the tag. At v10 such a response was dropped.

#### CMD_SEND_CONTROL_DATA (55, 0x37, v8) → OK / ERR 03; PUSH_CODE_CONTROL_DATA (0x8E)
`MyMesh.cpp:2015-2022`, push `:810-830`, receive filter `Mesh.cpp:70-76`, `createControlData` `Mesh.cpp:621-635`. Unchanged since v10.
- Request: `37 <payload ≥ 1>`. The guard is `len >= 2` **and** `payload[0] & 0x80`; otherwise the reply is `01 01`.
- On air: `CONTROL` (0x0B), sent **zero-hop** (`ROUTE_TYPE_DIRECT`, path 0). Reply **OK**, or **ERR 03** without a packet.
- Received: only a direct, zero-hop `CONTROL` packet with bit 7 of `payload[0]` set is taken. If connected, `8E <snr×4 int8> <rssi int8> <path_len> <payload>` is pushed, with the last packet's SNR and RSSI and `path_len` 0. It is **not queued**: lost if the app isn't connected.

The one use so far, node discovery (`repeater/MyMesh.cpp:789-844`; types `MyMesh.h:79-80`):
- Request payload: `8x <type filter> <tag 4> [<since 4>]`.
  - `x` bit 0 = "prefix only".
  - Filter bit `1 << ADV_TYPE_*`: `0x04` for repeaters.
- Answer payload: `9t <snr×4 as heard> <tag 4> <pubkey 32, or 8 if prefix only>`, `t` = the answerer's ADV_TYPE.
- Repeaters answer when the filter asks for them, unless they are hidden or not forwarding. They are rate-limited and add a random delay.
- **A companion does not answer** (it only pushes).

Example: discover repeaters, tag `0x44332211`:
```
app → radio   37 80 04 11 22 33 44
radio → app   00
radio → app   8e 1d b5 00 92 28 11 22 33 44 <repeater pubkey 32>     SNR 7.25, RSSI −75, it heard us at 10 dB
```

#### CMD_GET_STATS (56, 0x38, v8) → RESP_CODE_STATS (24, 0x18)
`MyMesh.cpp:1914-1964`. Request `38 <type>`, guard `len >= 2`. A type other than 0–2 gives **ERR 06**. Unchanged since v10.

| Type | Reply | Size |
|---|---|---|
| `00` core | `18 00 <batt_mv u16> <uptime_s u32> <err_flags u16> <outbound queue u8>` | 11 |
| `01` radio | `18 01 <noise_floor int16> <last_rssi int8> <last_snr×4 int8> <tx_air_s u32> <rx_air_s u32>` | 14 |
| `02` packets | `18 02 <recv> <sent> <sent_flood> <sent_direct> <recv_flood> <recv_direct> <recv_errors>`, each u32 | 30 |

- All little-endian.
- `err_flags`: `ERR_EVENT_FULL 0x01`, `CAD_TIMEOUT 0x02`, `STARTRX_TIMEOUT 0x04` (`Dispatcher.h:110-112, 139`).
- The uptime is the millisecond clock / 1000.
- The airtimes and the flood/direct counters are the Dispatcher's (`Dispatcher.h:183-189`). `recv`, `sent`, `recv_errors`, the noise floor and the last RSSI/SNR are the radio driver's.

Example: `38 00` → `18 00 6e 0f 10 0e 00 00 00 00 00` (3950 mV, 1 h, no errors, empty queue). `38 01` → `18 01 8c ff b5 1d 2c 01 00 00 10 0e 00 00` (−116 dBm, −75 dBm, 7.25 dB, 300 s TX, 3600 s RX).

#### CMD_SET_AUTOADD_CONFIG (58, 0x3A) → OK; CMD_GET_AUTOADD_CONFIG (59, 0x3B) → RESP_CODE_AUTOADD_CONFIG (25, 0x19)
`MyMesh.cpp:2023-2035`, bits `:147-151`, use `:304-340`. Unchanged since v10.
- SET: `3A <config> [<max_hops>]`. There is **no guard**: byte 1 is read even from a 1-byte frame. `max_hops` is capped at 64. Saved; always **OK**.
- GET: `3B` → `19 <config> <max_hops>` (3 bytes).
- `config` bits:
  - `0x01` overwrite the oldest non-favourite when full. This applies always.
  - `0x02` chat, `0x04` repeater, `0x08` room, `0x10` sensor. These auto-add bits matter only when `manual_add_contacts` bit 0 is set (SELF_INFO byte 47, SET_OTHER_PARAMS byte 1).
- `max_hops`: 0 = no limit, 1 = direct only, N = up to N−1 hops.

Example: `3b` → `19 1f 00` (all types, overwrite-oldest, no hop limit).

#### CMD_GET_ALLOWED_REPEAT_FREQ (60, 0x3C) → RESP_ALLOWED_REPEAT_FREQ (26, 0x1A)
`MyMesh.cpp:1032-1040, 2036-2044`.
- `3C` (no guard) → `1A` + n × `<lower u32 LE kHz> <upper u32 LE kHz>`.
- These are the frequencies at which SET_RADIO_PARAMS' optional byte 11 (`repeat`, v9+) is accepted; another one gives ERR 06 (`:1434-1440`).
- **Changed since v10**: the EU point is 869495 kHz, not 869000 (`v1.14.1 MyMesh.cpp:918`). A build can replace the list (`ALLOWED_REPEAT_FREQ_RANGE`).

Default reply (25 bytes): `1a 68 9b 06 00 68 9b 06 00 77 44 0d 00 77 44 0d 00 f0 01 0e 00 f0 01 0e 00` (433000, 869495, 918000).

#### CMD_SET_PATH_HASH_MODE (61, 0x3D, v10) → OK / ERR 06
`MyMesh.cpp:1504-1511`.
- `3D 00 <mode>`, guard `[1] == 0 && len >= 3`; any other form gives `01 01`.
- `mode >= 3`: **ERR 06**. Otherwise it is saved, and the reply is **OK**.
- Every flood this node starts then uses `mode + 1`-byte path hashes (`sendFlood(…, path_hash_mode + 1)`, `:491-500`). DEVICE_INFO byte 81 reports it.

Example: `3d 00 01` → `00` (2-byte hashes).

#### CMD_SEND_RAW_PACKET (65, 0x41, v1.16.0) → OK / ERR
`MyMesh.cpp:2045-2058`, parser `Dispatcher.cpp:149-189`.
- `41 <priority> <raw packet>`, guard `len >= 4`.
- The raw packet is a whole MeshCore packet as on air: `<header> [<transport codes 4>, if the route type has them] <path_len> <path> <payload>`.
- It is refused with **ERR 06** if the payload version is > 1, the path mode is 3, the path overruns, or the payload is over 184. With no packet free: **ERR 03**.
- Otherwise `sendPacket(pkt, priority, 0)` sends it **as is**: no seen-table mark, no path building, no scope. Reply **OK**.

Example: a zero-hop direct `RAW_CUSTOM` (header `(0x0F << 2) | 0x02` = `0x3E`): `41 00 3e 00 de ad be ef` → `00`.

#### CMD_RUN_CLI_COMMAND (66, 0x42, v14) → RESP_CODE_CLI_REPLY (29, 0x1D)
See "CLI and telemetry" above (`MyMesh.cpp:1118-1131`, `handleCommand` `:2079-2211`). In short:
- `42 <text ≥ 2 bytes>` → `1D <reply text>`, no NUL. The reply is at most 165 bytes (`reply_buf[166]`, `MyMesh.h`).
- Nothing goes on air.

Example with a prefix: `42 61 31 7c 67 65 74 20 6e 61 6d 65` (`a1|get name`) → `1d 61 31 7c 3e 20 41 6c 69 63 65` (`a1|> Alice`).

#### CMD_SEND_TXT_MSG (2): `txt_type` 3 (v14)
At v10, `txt_type` 3 got `01 01`: only 0 and 1 were taken (`v1.14.1 MyMesh.cpp:1008`). At v14 it is sent like 1, with `sendCommandData(…, txt_type, …)`, and the radio's timestamp is used (`MyMesh.cpp:1142-1152`). The frames are in "CLI and telemetry" above.

### (c) Responses and pushes added or changed since v10

| Code | Name | Layout | Since | Answer to / when |
|---|---|---|---|---|
| 24 `0x18` | RESP_CODE_STATS | Above (11 / 14 / 30 bytes) | v8 | GET_STATS |
| 25 `0x19` | RESP_CODE_AUTOADD_CONFIG | `19 <config> <max_hops>` | v10 | GET_AUTOADD_CONFIG |
| 26 `0x1A` | RESP_ALLOWED_REPEAT_FREQ | `1A (<lo u32> <hi u32>)*` | v9 | GET_ALLOWED_REPEAT_FREQ |
| 27 `0x1B` | RESP_CODE_CHANNEL_DATA_RECV | `1B <snr×4> 00 00 <chan> <path_len> <type u16> <len> <data>` | **v11** | SYNC_NEXT_MESSAGE (queued) |
| 28 `0x1C` | RESP_CODE_DEFAULT_FLOOD_SCOPE | `1C`, or `1C <name 31> <key 16>` | **v11** | GET_DEFAULT_FLOOD_SCOPE |
| 29 `0x1D` | RESP_CODE_CLI_REPLY | `1D <text>` | **v14** | RUN_CLI_COMMAND |
| `0x8C` | PUSH_CODE_BINARY_RESPONSE | `8C 00 <tag 4> <data>` | before v10; **also for unhandled responses since v1.18.0** | BINARY_REQ, ANON_REQ, any stray RESPONSE |
| `0x8E` | PUSH_CODE_CONTROL_DATA | `8E <snr×4> <rssi> <path_len> <payload>` | v8 | Zero-hop CONTROL packets heard |
| `0x83` | PUSH_CODE_MSG_WAITING | `83` | – | Also after a queued `1B` (v11) |

No error code was added: the codes are still 1–6 (§2.4).

### Mesh layer or protocol only

The mesh library needed is **the one we have**: the release is our pin (v1.19.0 changes no frame either). Every primitive below is in lib/meshcore_upstream already (`sendGroupData`, `sendAnonReq`, `sendRequest`, the transient slots, `sendCommandData(txt_type)`, `onCLICommandRecv`, `createControlData`, `tryParsePacket`, the Dispatcher's counters, 6-byte ACKs), with **one exception**: the scope's `TransportKey` (`TKS.cpp`) is not vendored. Adding it means taking `src/helpers/TransportKeyStore.{h,cpp}` at the same pin, not a newer library.

"Mesh layer" below means work in `lib/mesh` (`MeshNode`, whose overrides are empty for these today: `onCLICommandRecv`, `onCommandDataRecv`, `onContactRequest`), not a library bump.

| Item | Needs | Why |
|---|---|---|
| DEVICE_INFO `[1]` = 14; the other frames | Protocol only | No layout changed |
| `CONTACTS_START` count | Protocol only | Ours lists the node list, which has no transient slots |
| SET_FLOOD_SCOPE_KEY `36 01` / `36 00` | Protocol only, while no scope is used. With a non-null key: **mesh layer** (transport-coded floods, `TKS.cpp`). | Answering `00` and flooding unscoped is upstream's exact behaviour with no keys |
| SET/GET_DEFAULT_FLOOD_SCOPE (63/64 → 28) | Protocol only to store and answer. Using it: **mesh layer**, as above. | |
| SEND_CHANNEL_DATA (62), CHANNEL_DATA_RECV (27) | **Mesh layer** | Our channel sends don't go through `BaseChatMesh` (`mesh_node.cpp:100`); GRP_DATA must be sent, and received into the queue |
| RUN_CLI_COMMAND (66 → 29) | Protocol + the device's own commands; no mesh | Nothing on air |
| SEND_TXT_MSG `txt_type` 1/3; CLI replies; CLI commands received | **Mesh layer** | `sendCommandData`, `onCommandDataRecv`, `onCLICommandRecv` |
| SEND_BINARY_REQ (50) → `8C` | **Mesh layer** | `sendRequest(data)`, and RESPONSEs matched by tag (`onContactResponse` today serves the login only) |
| Unhandled RESPONSE → `8C 00 …` | **Mesh layer** | The same hook |
| SEND_ANON_REQ (57) to a non-contact | **Mesh layer** | `sendAnonReq` plus a transient peer. The 8 slots must stay off the node list (Q326). |
| SEND_CONTROL_DATA (55), `8E` | **Mesh layer** | Zero-hop CONTROL out; `onControlDataRecv` in |
| GET_STATS (56) | **Mesh layer** (data only) | Dispatcher counters exist; the radio's counters, noise floor and last RSSI/SNR come from our LoRa driver |
| SET/GET_AUTOADD_CONFIG (58/59) | Protocol only | Ours adds every node heard, and evicts the oldest non-favourite: GET can answer fixed values; SET can be refused or ignored |
| GET_ALLOWED_REPEAT_FREQ (60) | Protocol only | Ours doesn't repeat. Inferred: `1A` with no pairs tells the app there is nothing to offer. |
| SET_PATH_HASH_MODE (61) | **Mesh layer**, or refuse it | Changes the hash size of every flood we start |
| SEND_RAW_PACKET (65) | **Mesh layer** | `tryParsePacket` + `sendPacket`. It puts arbitrary bytes on air: refuse it unless a use appears. |
| 6-byte ACKs, empty slots ignored | Mesh layer, **already done** | They are in the library at the pin |

### What the app relies on (inferred)

The official app's source isn't public, so this list is inferred:
- **At connect**, app v1.51.1 told 10 sent DEVICE_QUERY, APP_START, SET_DEVICE_TIME, GET_CONTACTS, GET_CHANNEL (one past the 8 slots too), SET_FLOOD_SCOPE_KEY `36 00`, SYNC_NEXT_MESSAGE, GET_CONTACT_BY_KEY and GET_ADVERT_PATH (docs/milestones/M6.md, steps 3–4).
- **Told 14**, it may also send `36 01` (v12) and GET_DEFAULT_FLOOD_SCOPE (v11) at connect, if it shows a region setting. Unverified: the phone's log is the check.
- **Behind screens, not at connect**: RUN_CLI_COMMAND (a device console), BINARY_REQ, ANON_REQ and CONTROL_DATA (repeater status, neighbours and discovery), GET_STATS (a statistics page), GET/SET_AUTOADD_CONFIG (contact settings), and GET_ALLOWED_REPEAT_FREQ (the radio settings, with repeat). Each `01 01` should cost only its screen, as GET_ADVERT_PATH's did. Not checked.

---

## For M7 step 2: every command left, and remote admin of a repeater

What upstream does for every companion command the device still refuses, with remote administration of a repeater first. Read in upstream on 2026-12-09. Citations follow the rest of this file: with no prefix, they are at our pin `81dbae5` (companion-v1.18.0). `v1.19.0 File:N` is at the newer release tag (below), commit `a2921870ce519bc05db29e1a8aa6d717ba19624c`.

Further abbreviations:

| Short | Path |
|---|---|
| `repeater/MyMesh.{cpp,h}` | `examples/simple_repeater/…` (as in the CLI section) |
| `room/MyMesh.cpp` | `examples/simple_room_server/MyMesh.cpp` |
| `CLI.cpp`, `CLI.h` | `src/helpers/CommonCLI.{cpp,h}` |
| `GPS.cpp` | `src/helpers/CommonGpsPrefs.cpp` |
| `ACL.cpp`, `ACL.h` | `src/helpers/ClientACL.{cpp,h}` |
| `RP.h` | `src/helpers/RoutingPolicy.h` |
| `Identity.cpp`, `Dispatcher.cpp` | `src/…` |
| `DataStore.cpp` | `examples/companion_radio/DataStore.cpp` |
| `js` | meshcore.js (`github.com/meshcore-dev/meshcore.js`) at `af77cb0`, `src/connection/connection.js` |
| `py` | meshcore_py (`github.com/meshcore-dev/meshcore_py`) at `8c77d63`, `src/meshcore/…` |

The official app's source isn't public. meshcore.js comes from the same author as the app, so it is the closest open view of what the app sends. Where this section says what "the app" does, it is **Inferred** from meshcore.js and meshcore_py unless stated otherwise.

### 1. Newer upstream releases

**There is a newer release: v1.19.0, published 2026-12-03.** GitHub lists "Companion Firmware v1.19.0" (marked Latest, `companion-v1.19.0`), "Repeater Firmware v1.19.0" (`repeater-v1.19.0`) and "Room Server Firmware v1.19.0" (`room-server-v1.19.0`). All three tags are on commit **`a2921870ce519bc05db29e1a8aa6d717ba19624c`**, 301 commits after our pin. `dev` is 2 commits further on and still says v1.19.0.

- **`FIRMWARE_VER_CODE` is still 14** (`v1.19.0 MyMesh.h:7`). `FIRMWARE_VERSION` is `"v1.19.0"` and the build date is `"3 Dec 2026"` (`v1.19.0 MyMesh.h:10-14`).
- **No command, response or push was added, removed or changed in layout.** The code tables (`MyMesh.cpp:9-140`) are identical.
- **The companion's behaviour changed in three places only:**
  - `CMD_SEND_CHANNEL_TXT_MSG` gains its `len >= 7` guard (`v1.19.0 MyMesh.cpp:1167`). Ours already refuses short frames (section 8).
  - `CMD_ADD_UPDATE_CONTACT` forces a NUL at the end of the 32-byte name ("the app is not trusted to NUL-terminate", `v1.19.0 MyMesh.cpp:205`).
  - `handleCommand` (RUN_CLI_COMMAND, and CLI from contacts) answers more: the `gps …` commands (`v1.19.0 MyMesh.cpp:2085`), `get/set buzzer` (`:2122`), `get/set ble.name` (`:2144-2167`), `get/set adc.multiplier` (`:2231`), `ui.*` with a display, and `tz.offset` in quarter hours (`:2258`). These are the ones "Newer upstream" above found on `dev`; they are now released.
- **The mesh library changed** (`git diff 81dbae5 a2921870 -- src/helpers/BaseChatMesh.cpp`):
  - The three fixes we carry (PATCHES.md) are in it.
  - **A received text is dropped unless it is valid UTF-8**, with no control character other than tab, LF or CR, and only zero padding after its NUL (one extended attempt byte allowed) (`v1.19.0 BaseChatMesh.cpp:246-249`, `UTF8Helpers.h:56`). This covers plain, signed and CLI text.
  - In `onAckRecv`, `markDoNotRetransmit()` moved after the flood test, because it overwrites the header (`v1.19.0 BaseChatMesh.cpp:384-394`).
  - `Dispatcher.h` gains `ERR_EVENT_DIAG1` (`1 << 8`), a role's own error flag, which shows in the repeater's status `err_events`.
- **What a v1.19.0 repeater does differently** (`git diff 81dbae5 a2921870 -- examples/simple_repeater`):
  - **A third password, read-only** (`ro_password`, `set ro.password`). Logging in with it gives role `PERM_ACL_READ_ONLY` (1) (`v1.19.0 repeater/MyMesh.cpp:117-118`).
  - **Guest and read-only logins are "shared logins"**: never saved, evicted first, and they never evict a saved entry. A full table of admins refuses them, with no answer (`v1.19.0 ACL.cpp:97-127`, `repeater/MyMesh.cpp:128-142`).
  - **Requests have their own replay counter**, `last_req_timestamp`. At the pin, requests, logins and CLI shared `last_timestamp` (`v1.19.0 repeater/MyMesh.cpp:804-808`).
  - **New request types `08` subscribe and `09` unsubscribe** (telemetry pushed when it changes; §2.5).
  - **A CLI command must be valid UTF-8 text** (as above). Otherwise it is dropped and `ERR_EVENT_DIAG1` is set (`:837-839`).
  - **It refuses a command that is one of its own last 16 replies sent back** (`ReplyEchoGuard`, `:840`, `:884`).
  - The CLI's passwords must differ from each other, the GPS commands moved to `GPS.cpp`, and `set/get advert.loc` is new (CLI table below).
- **Room server v1.19.0**: the same UTF-8 and echo checks on CLI and posts, and the duplicate counters are capped at `0xFFFF` in its status (`v1.19.0 room/MyMesh.cpp:175-176, 452-456`).

A bump of lib/meshcore_upstream to v1.19.0 would bring only the `BaseChatMesh.cpp` text check, the ACK reordering and `UTF8Helpers.h`. The three PATCHES.md entries drop. Nothing in this section needs the bump.

### 2. Remote administration of a repeater, as the app does it

#### 2.1 What a repeater keeps about its clients

A repeater has no contacts. It has an **access list** (`ClientACL`) of up to `MAX_CLIENTS` = 32 clients (`ACL.h:46-47`). Each entry holds a public key, a permissions byte, the client's out path, the shared secret, and the last timestamps (`ACL.h:14-41`).

- **Role** is the low 2 bits of the permissions byte (`ACL.h:7-11`): `0` guest, `1` read-only, `2` read-write, `3` admin.
- **Only a client in the access list can be heard.** The repeater's `searchPeersByHash` scans the access list only (`v1.19.0 repeater/MyMesh.cpp:751`). A REQ or TXT_MSG from a node that isn't in it can't be decrypted and gets no answer at all.
- **What gets a node into the list:**
  - logging in (ANON_REQ with a password, §2.2), or
  - an admin's `setperm <key> <perms>` (CLI table), which computes the shared secret without any login (`ACL.cpp:128-152`).
- **Saved entries**: at the pin, every entry whose permissions aren't 0 is saved to flash. A guest's permissions are 0, so a guest is never saved (`ACL.cpp:61-64`). At v1.19.0, shared logins (guest, read-only) aren't saved either. An admin stays in the list across the repeater's restarts.

What each role may do on a repeater (`v1.19.0 repeater/MyMesh.cpp:292-506, 830`):

| Ask | Guest (0) | Read-only (1) | Admin (3) |
|---|---|---|---|
| Status (`01`) | ✔ | ✔ | ✔ |
| Telemetry (`03`) | base only (battery, MCU temperature) | ✔ | ✔ |
| Access list (`05`) | – | – | ✔ |
| Neighbours (`06`), owner info (`07`) | ✔ | ✔ | ✔ |
| Subscribe/unsubscribe (`08`/`09`, v1.19.0) | – | ✔ | ✔ |
| **Any CLI command** (TXT_MSG `txt_type` 0, 1 or 3) | – | – | ✔ |

**The repeater's CLI is admin-only: every command, read or write.** There is no read-only command set: a guest or read-only client's TXT_MSG is ignored silently (`client->isAdmin()`, `v1.19.0 repeater/MyMesh.cpp:830`). Read-write (2) is defined but the repeater gives it nothing beyond read-only. Inferred: it is the room server's posting role.

#### 2.2 Login: CMD_SEND_LOGIN (26, 0x1A) → SENT, later PUSH_CODE_LOGIN_SUCCESS (0x85) or nothing
Companion: `MyMesh.cpp:1577-1597`. Sender: `BCM.cpp:603-639` (lib/meshcore_upstream has it). Repeater: `v1.19.0 repeater/MyMesh.cpp:103-165, 699-749`.

Request: `1A <pubkey 32> <password>`. Guard: `len >= 33`. The password is the rest of the frame (`js` `sendCommandSendLogin`). It may be empty.
- The firmware NUL-terminates the frame in place. **The password is truncated to 15 bytes** on air (`BCM.cpp:612, 616`).
- The contact is looked up by its full key. If it is unknown, the reply is **ERR 02**.
- If no packet can be had, the reply is **ERR 03**.
- Otherwise:
  - `clearPendingReqs()` runs: **any pending status, telemetry, discovery or binary request is forgotten**, and their late answers come as `8C` (`MyMesh.h:192-194`).
  - `pending_login` = the first 4 bytes of the **key** (not a tag).
  - The reply is `RESP_CODE_SENT`: `06 <1 if flood> <key[0..3]> <timeout u32>`. **`[2..5]` is the key prefix, not a tag.**

On air, `ANON_REQ` (0x07): `dest_hash(1) ‖ our pubkey(32) ‖ MAC(2) ‖ AES(plaintext)` (`Mesh.cpp`, `createAnonDatagram`). It goes flood (scoped, as in the rest of this file) if the contact has no path, otherwise direct.

| Off | Size | Field (plaintext, to a repeater or a sensor) |
|---|---|---|
| 0 | 4 | Our `getCurrentTimeUnique()`, uint32 LE. The repeater uses it as a **replay check**: it must be greater than the last one it saw from us (`v1.19.0 repeater/MyMesh.cpp:129-132`). |
| 4 | n ≤ 15 | Password, no NUL (the AES padding is zeros) |

For a **room**, a 4-byte `sync_since` comes between the two (`BCM.cpp:610-614`). Ours already sends that form (M6, Q339).

**What the repeater does** (`v1.19.0 repeater/MyMesh.cpp:103-165`). A first byte of 0 or ≥ `0x20` is taken as a login (`:710`).
1. **Empty password, and the sender is already in the access list**: accepted with its stored permissions. No password check, and no replay check.
2. Otherwise the password is compared, in order: admin (`password`) → role 3; read-only (`ro_password`, if set, v1.19.0) → role 1; guest (`guest_password`) → role 0. **The guest password is empty by default** (`CLI.h:270`), so **an empty password logs anyone in as a guest** on a repeater whose owner never set one.
3. A wrong password gets **no answer at all**. A replayed timestamp, or a full table, also gets none.
4. On success: the entry is added or updated, `last_timestamp = ts`. An admin login schedules a save to flash 5 s later. If the login came flood, the stored out path is cleared.

**The answer** is a `RESPONSE`, 13 bytes of plaintext (`v1.19.0 repeater/MyMesh.cpp:155-164`):

| Off | Size | Field |
|---|---|---|
| 0 | 4 | The repeater's clock (`getCurrentTimeUnique`), uint32 LE: **not our timestamp reflected** |
| 4 | 1 | `RESP_SERVER_LOGIN_OK` = 0 |
| 5 | 1 | 0. Legacy: it was the recommended keep-alive interval /16. |
| 6 | 1 | `1` if admin, else `0`. A room sends `1` admin, `2` for permissions 0, else `0` (`room/MyMesh.cpp:387`). |
| 7 | 1 | The permissions byte (role in bits 0–1) |
| 8 | 4 | Random |
| 12 | 1 | `FIRMWARE_VER_LEVEL` = 2 (`v1.19.0 repeater/MyMesh.cpp:54`) |

The answer's route (`RP.h:39-44`, `v1.19.0 repeater/MyMesh.cpp:726-748`):
- A flood login is answered by a **PATH return carrying the response**, so we learn a path to the repeater.
- A direct login is answered direct, by the stored path, or by flood.
- It is sent 300 ms after the login (`SERVER_RESPONSE_DELAY`).

**What the companion pushes** (`MyMesh.cpp:690-729`). Any RESPONSE from a contact whose key starts with `pending_login` is taken as the login answer, and `pending_login` is cleared. If it came in a PATH, `81 <key 32>` is pushed first (`BCM.cpp:353-375`).

| Answer | Push |
|---|---|
| `data[4..5]` = `"OK"` (a very old server) | `85 00 <key prefix 6>`, 8 bytes |
| `data[4]` = 0 | **`85 <data[6] is-admin> <key prefix 6> <data[0..3] server clock 4> <data[7] permissions> <data[12] fw level>`, 14 bytes**. If `data[5]` were non-zero, a keep-alive connection would start (`startConnection`). No current server sends one (2.3). |
| anything else | `86 00 <key prefix 6>`, 8 bytes (`PUSH_CODE_LOGIN_FAIL`) |

- **A wrong password never produces `86`**: the repeater sends nothing, so the app's wait simply times out. `js` `login()` doesn't even listen for `86`: it rejects on SENT's timeout + 1 s (`js:1624-1688`).
- `py` reads `permissions` = byte 1 and `is_admin = byte1 & 1`, then `server_timestamp`, `acl_permissions` and `fw_ver_level` only if the frame is long enough (`py` `reader.py:692-713`). Inferred: the app reads both forms the same way and enables its admin screens from byte 1 or byte 12.

Worked example: admin login, first contact, by flood. The repeater's key is `5a…`, the password "pw", fake values:
```
app → radio   1a 5a <31 more key bytes> 70 77                       SEND_LOGIN
radio → app   06 01 5a 11 22 33 34 12 00 00                         SENT: flood, key prefix 5a112233, 4660 ms
on air →      ANON_REQ: <5a> <our key 32> <MAC 2> AES(05 41 15 69 70 77)
on air ←      PATH to us, extra RESPONSE: 10 41 15 69 00 00 01 03 9e 2c 71 04 02
radio → app   81 5a <31 more key bytes>                             PATH_UPDATED
radio → app   85 01 5a 11 22 33 44 55 10 41 15 69 03 02             LOGIN_SUCCESS: admin, clock 0x69154110, perms 3, level 2
```

#### 2.3 Keep-alive, HAS_CONNECTION and LOGOUT

- **No current server asks for a keep-alive.** The repeater (`v1.19.0 repeater/MyMesh.cpp:158`) and the room (`room/MyMesh.cpp:386`) both send byte 5 = 0. The companion therefore never calls `startConnection` (`MyMesh.cpp:705-708`), and `checkConnections` never sends `REQ_TYPE_KEEP_ALIVE` (`BCM.cpp:786-834`).
- **A repeater doesn't answer `02` keep-alive at all**: it isn't in its `handleRequest`.
- So after a repeater login, upstream's `HAS_CONNECTION` (`1C <key 32>`) answers **`01 02`**, and `LOGOUT` (`1D <key 32>`) forgets nothing and answers `00` (`MyMesh.cpp:1741-1751`). The repeater forgets nobody either: a guest lasts until it is evicted; an admin lasts on flash until an admin's `setperm <key> 0`.
- **A login lasts as long as the repeater keeps the entry.** There is no session to renew. The app logs in again whenever it opens the admin screen (inferred; `js` has no session state).

#### 2.4 Status: CMD_SEND_STATUS_REQ (27, 0x1B) → SENT, later PUSH_CODE_STATUS_RESPONSE (0x87)
`MyMesh.cpp:1630-1650`, sender `BCM.cpp:690-715`, answer `MyMesh.cpp:730-744`.

Request: `1B <pubkey 32>`. Guard: `len >= 33`. Unknown key: **ERR 02**. No packet: **ERR 03**.
- Otherwise `clearPendingReqs()`, and `pending_status` = **the first 4 bytes of the key** ("legacy matching scheme"; the comment says "FUTURE: pending_status = tag").
- Reply: `06 <flood> <tag 4> <timeout 4>`. `[2..5]` is the request's tag, but the answer is matched by key.

On air: `REQ`, the 13-byte form: `<tag 4> 01 00 00 00 00 <random 4>`. It goes flood or direct, as for telemetry (CLI section).

The repeater answers any client in its list, a guest included: `RESPONSE` `<tag 4 reflected> <RepeaterStats 56>`, 60 bytes (`v1.19.0 repeater/MyMesh.cpp:297-320`). The companion pushes the first RESPONSE longer than 4 bytes from that key while `pending_status` is set: **`87 00 <key prefix 6> <the response after its tag>`**, 64 bytes for a repeater. The tag isn't in the push.

`RepeaterStats` (`v1.19.0 repeater/MyMesh.h:45-64`). All fields are little-endian, with no padding. "Push offset" is the offset in the `87` frame.

| Struct off | Push off | Type | Field | Source |
|---|---|---|---|---|
| 0 | 8 | u16 | `batt_milli_volts` | `board.getBattMilliVolts()` |
| 2 | 10 | u16 | `curr_tx_queue_len` | packets waiting to send |
| 4 | 12 | i16 | `noise_floor`, dBm | radio |
| 6 | 14 | i16 | `last_rssi`, dBm | radio |
| 8 | 16 | u32 | `n_packets_recv` | radio driver |
| 12 | 20 | u32 | `n_packets_sent` | radio driver |
| 16 | 24 | u32 | `total_air_time_secs`, TX | Dispatcher |
| 20 | 28 | u32 | `total_up_time_secs` | uptime |
| 24 | 32 | u32 | `n_sent_flood` | Dispatcher |
| 28 | 36 | u32 | `n_sent_direct` | Dispatcher |
| 32 | 40 | u32 | `n_recv_flood` | Dispatcher |
| 36 | 44 | u32 | `n_recv_direct` | Dispatcher |
| 40 | 48 | u16 | `err_events`: `0x01` queue full, `0x02` CAD timeout, `0x04` start-RX timeout, `0x100` DIAG1 (v1.19.0: a bad CLI text) | `Dispatcher.h:110-113` |
| 42 | 50 | i16 | `last_snr` × 4 | radio |
| 44 | 52 | u16 | `n_direct_dups` (capped at `0xFFFF` from v1.19.0) | seen table |
| 46 | 54 | u16 | `n_flood_dups` (the same) | seen table |
| 48 | 56 | u32 | `total_rx_air_time_secs` | Dispatcher |
| 52 | 60 | u32 | `n_recv_errors` | radio driver |

- A **room server's** struct is the same up to offset 47, then `u16 n_posted, u16 n_post_push`: 52 bytes (`room/MyMesh.cpp:24-39`).
- `js` reads the last two u32 only if present (`js:1729-1748`), so a shorter, older struct is fine.
- **The same answer by BINARY_REQ**: `32 <key> 01` → `8C 00 <tag 4> <stats 56>` (our step 1, §"CMD_SEND_BINARY_REQ"). `py` uses that form and matches by tag (`py` `commands/binary.py:20-45`). `js` uses 27 and matches `87` by key prefix (`js:1690-1777`). Inferred: the app uses 27, as `js` does.
- **No answer if we aren't in the repeater's list** (2.1). Then the app times out after SENT's timeout.

Example: `1b 5a <31>` → `06 00 07 41 15 69 f4 0a 00 00`, later `87 00 5a 11 22 33 44 55 6e 0f 00 00 8c ff b5 ff …` (3950 mV, empty queue, −116 dBm noise, −75 dBm last RSSI, …).

#### 2.5 Every request a repeater answers

**Logged-in requests**: `REQ` plaintext `<tag 4> <type> <params…>`, sent by `SEND_BINARY_REQ` (50) as `32 <key 32> <type> <params…>`, answered `8C 00 <tag 4> <answer after the tag>`.
- Each needs an access-list entry (2.1).
- **Replay check**: the tag must be greater than the client's last one: at the pin `last_timestamp`, shared with login and CLI; at v1.19.0 `last_req_timestamp` (`v1.19.0 repeater/MyMesh.cpp:804`).
- A flood request is answered by a PATH return (we learn a path); a direct one goes direct, by the stored path or flood (`:810-826`).

| Type | Request after the type byte (as `js`/`py` send it) | Answer after the 4-byte tag | Who | Cite (`v1.19.0 repeater/MyMesh.cpp`) |
|---|---|---|---|---|
| `01` status | nothing needed. Command 27 sends `00 00 00 00 <random 4>`. | `RepeaterStats`, 56 bytes (2.4) | all | `:297-320` |
| `02` keep-alive | – | **no answer** | – | not handled |
| `03` telemetry | `<inverse mask> 00 00 00 <random 4>`, as in the CLI section | CayenneLPP: ch 1 voltage, the sensors the mask and role allow, ch 1 MCU temperature. A guest gets base only. | all | `:321-342` |
| `05` access list | `00 00` (both must be 0, or no answer) | `(<key prefix 6> <permissions 1>)*`, at most 25 entries (`ofs + 7 <= 180`). Entries with permissions 0 (guests) are left out. | admin | `:343-356` |
| `06` neighbours | `00` (version) `<count 1> <offset u16> <order 1> <prefix_len 1> <random 4>`. Order: 0 newest first, 1 oldest, 2 strongest SNR, 3 weakest. `js` sends count 10 and prefix 8 (`js:2351-2376`); `py` count 255 and prefix 4. | `<total i16> <returned i16> (<key prefix n> <heard secs ago u32> <snr×4 i8>)*`. At most 130 bytes of entries: 10 entries with an 8-byte prefix, 14 with 4. Only **repeaters heard zero-hop** (not by a Share) are neighbours (`:778-788`), and those answering its `discover.neighbors` (`:977`), at most `MAX_NEIGHBOURS` (a build flag, often 50; 0 means always empty). | all | `:357-452` |
| `07` owner info | nothing | `"<fw version>\n<node name>\n<owner info>"` (`FIRMWARE_VER_LEVEL` ≥ 2) | all | `:453-456` |
| `08` subscribe (v1.19.0) | `<push_tag 4> <timeout_secs u16> <reserved 1> <deltas_len 1> <min deltas, LPP, 3..14 bytes>` | `<granted secs u16> 00 00 <scope name>`, or `00 00 00 00` if refused. It needs a region scope (`region default`, or the request's scope). | read-only, admin | `:464-492` |
| `09` unsubscribe (v1.19.0) | nothing | `00`×8 then 2 random bytes | read-only, admin | `:494-503` |

**Pushed telemetry after `08`** (v1.19.0, `:1455-1499`):
- Every 60 s the repeater reads its sensors. When a value moved more than the subscriber's minimum, it sends an unsolicited `RESPONSE`: `<push_tag 4> <its clock 4> <LPP>`.
- It goes direct by the subscriber's path, or **flood scoped with the subscription's region key**.
- A companion has no pending request for it, so it arrives as the **unhandled `8C 00 <push_tag> <clock> <LPP>`** (v1.18.0 behaviour, in "From protocol v10 to v14").
- A subscription lasts at most 3600 s (`TELEM_SUBSCRIBE_MAX_SECS`).

**Anonymous requests** (no login; `SEND_ANON_REQ`, 57; in "From protocol v10 to v14"):
- `01` regions, `02` owner (name and owner info), `03` basic (clock and features).
- **Answered only if they come direct** (`v1.19.0 repeater/MyMesh.cpp:712-720`), and **rate-limited** (`anon_limiter`).

#### 2.6 CLI to a repeater
Our step 1 sends it: `SEND_TXT_MSG` `txt_type` 1 or 3 (CLI section).

What the repeater requires (`v1.19.0 repeater/MyMesh.cpp:830-905`):
1. An **admin** entry in its access list. Anything else is ignored with no answer.
2. `txt_type` 0, 1 or 3. A `txt_type` 0 command is ACKed (legacy); 1 and 3 aren't.
3. v1.19.0: valid UTF-8 text (§1), and not one of its own last 16 replies.
4. **Timestamp ≥ the client's `last_timestamp`**:
   - **equal is a retry**: it isn't run and gets no reply (a `txt_type` 0 retry is still ACKed);
   - **older is dropped silently**.
   - At v1.19.0 logins share this counter, requests don't.

The reply: `TXT_MSG` `<its clock 4> 04 <text>`, 600 ms later, direct or flood. It reaches the app as `CONTACT_MSG_RECV_V3` with `txt_type` 1 (CLI section). The `xx|` prefix is reflected (`v1.19.0 repeater/MyMesh.cpp:1371-1375`), and `js`/the app use it to match replies (inferred). The command set is the next table but one.

#### 2.7 What fails on our device today, and the gap

| Step | Upstream | Ours now | Why |
|---|---|---|---|
| Login to a repeater | 26 → SENT, later `85` | **`01 04`** | `MeshNode::login` refuses a node that isn't a room (`lib/mesh/src/mesh_node.cpp:300`); M6 Q339 took rooms only |
| Status | 27 → SENT, later `87` | **`01 01`** | Not taken (refused list) |
| Status, neighbours, access list, owner by BINARY_REQ (50) | SENT, later `8C` | **SENT, then nothing** | We are not in the repeater's list, so it can't decrypt us (2.1) |
| Telemetry of a repeater (39) | as above | **SENT, then nothing** | The same |
| CLI (`txt_type` 1/3) | Answered for an admin | **SENT, then nothing** | The same, and the CLI needs the admin role |
| Owner, clock (ANON_REQ 57, direct) | `8C` | **Works** | No login needed (step 1, Q434) |
| Trace (36), path discovery (52) | SENT, later `89` / `8D` | **`01 01`** | Not taken |

**One exception**: if the repeater's owner ran `setperm <our key> 3` on it, or our key logged in as admin from another firmware, we are in its list. Then 50, 39 and CLI work today without a login.

What the device needs on its side (in the mesh layer unless stated):
1. **Login to repeaters and sensors**: `sendLogin` with the non-room plaintext (`BCM.cpp:615-619`, already vendored). Match the answer by the key prefix, as rooms are now (`MeshNode::onContactResponse`). Push `85`, preferably in the 14-byte form, since the server clock, permissions and level are in the answer; `86` for any other answer; nothing on a wrong password.
   - **Whether to keep the admin password** is a decision. Rooms keep theirs (Q341). Upstream keeps no password; the app may (inferred).
2. **Status (27)**: `sendRequest(contact, 01)`. Match by key prefix (upstream) or by tag. Push `87 00 <prefix 6> <payload after tag>`.
3. **Replay safety of our clock**: upstream's tags and CLI timestamps are `getCurrentTimeUnique()`. Ours is the real time when known, **otherwise seconds since start** (`HostRtc`, `lib/mesh/src/mesh_node.h:244-251`). After a restart without time, every login, request and CLI command to a repeater that has seen us before is **dropped as a replay** until our clock passes the last real time it saw. The device must have real time before it administers a repeater.
4. **Pending requests**: upstream keeps **one** outstanding request of any kind (`clearPendingReqs`). Ours keeps 8 by tag (`requests_`), and one login. Either is compatible with an app that waits for each answer (`js` serialises them).
5. **Timeouts**: SENT's timeout is upstream's estimate for **one packet** (flood `500 + 16·t`, direct `500 + (6·t + 250)·(hops+1)`). The answer comes ≥ 300 ms (request) or 600 ms (CLI) after arrival, and the app adds its own margin (`js`: +1 s).
6. **Trace (36) → `89`, path discovery (52) → `8D`**: §3.
7. **The repeater must be in our node list** (24 entries, the oldest non-favourite evicted). The app's admin screen addresses it by full key: `01 02` if it was evicted.

### The repeater's remote CLI, command by command

Every command a **repeater-v1.19.0** runs from a remote admin. Sources at that tag:
- `v1.19.0 repeater/MyMesh.cpp:1334-1423`, the repeater's own commands, tried first;
- then `v1.19.0 CRP.cpp:47-248`, the radio;
- then the board's hook (`v1.19.0 CLI.cpp:189-192`);
- then `v1.19.0 CLI.cpp:183-1040`, the common commands;
- with the GPS commands in `v1.19.0 GPS.cpp:81-319`.

Defaults are those of a new install: `NodePrefs` (`v1.19.0 CLI.h:29-80, 267-274`), then the repeater's constructor (`v1.19.0 repeater/MyMesh.cpp:1027-1073`). A build's `-D` flags can override those marked "build".

**Rules for every command** (`v1.19.0 repeater/MyMesh.cpp:830-905`, §2.6):
- **Admin only.** A guest or read-only client gets no answer to any command, a read included.
- **Matching.** Leading spaces are skipped. An `xx|` prefix (3 bytes, when the command is longer than 4) is copied to the reply's start (`:1371-1375`).
  - `get …` / `set …` keys and most action words are matched **by prefix** (`memcmp`). So `reboot` also matches `rebooting`, `ver` matches `verbose`, and `advert` matches `advertise`. `get radio` / `get freq` / `get af` etc. in `CRP.cpp` are exact (`strcmp`).
  - The radio file is tried before the common one.
  - What matches nothing gets `Unknown command`. A `set` key that matches nothing gets `unknown config: <rest>`, a `get` key `??: <rest>` (`CLI.cpp:444-446, 692-695, 845-847`).
- **Serial only.** Commands guarded by `sender_timestamp == 0` run only on the repeater's USB console. Remotely they fall through to the reply shown in the table.
- **Length of a command.** The companion sends at most **160 bytes** of text (`MAX_TEXT_LEN`, `BCM.cpp:505-506`), and the `xx|` prefix counts.
  - On the repeater, `set radio`, `tempradio` and `sensor set` copy their argument into a **132-byte** buffer with `strcpy` (`v1.19.0 CRP.cpp:56-57`, `CLI.h:347`, `CLI.cpp:255, 317`). **Inferred:** an argument over 131 bytes overruns it. Keep those short.
  - v1.19.0 drops a command that isn't valid UTF-8 or has control characters (§1).
- **Length of a reply.** Handlers write at most about 160 characters (most use `snprintf(…, 160)`; some lists stop early: `neighbors` at 134).
  - The reply datagram is created only if `5 + reply length ≤ 167` (`createDatagram`, `Mesh.cpp:488-490`). So **a reply over 162 bytes, the `xx|` prefix included, is not sent at all**: not split, not truncated.
  - A full 160-character `region` export behind a prefix is lost that way.
  - Long lists page themselves: `sensor list <start>` ends with `... next:<i>`.
- **No rate limit** on CLI (only anonymous requests and discovery are limited). **Replay rule**: the command's timestamp must be ≥ the last one from that client. An equal timestamp is a retry and is not run again: it gets no reply. An older one is dropped. Our device's commands carry its clock (§2.7 item 3).
- **The reply** comes 600 ms after the command (`CLI_REPLY_DELAY_MILLIS`, `:72`), direct by the client's path, or flood.
- **Saved** means `savePrefs()` → `/prefs.json` on the repeater's flash (`CLI.cpp:143-168`). Radio-file commands save only when they changed something (`CLI.cpp:184-186`).
  - Quirk: any save turns a local advert interval under 60 min off. The new-install default is 2 min, so **the first saved change of any setting sets `advert.interval` to 0** (`CLI.cpp:162-165`).
- **Danger** marks a command that can cut the admin off, erase or replace something, or expose a secret or a position.

| Command | Who | Value as parsed | Default | Presets | Reply | Side effects | Help text |
|---|---|---|---|---|---|---|---|
| `get radio` / `set radio <MHz>,<kHz>,<sf>,<cr>` | admin | Comma-separated floats/ints: 150–2500 MHz, 7–500 kHz, SF 5–12, CR 5–8 (`CRP.cpp:48-74`) | build `LORA_FREQ/BW/SF/CR`; source fallback 915.0, 250, 10, 5 (`repeater/MyMesh.cpp:8-19, 1035-1038`) | **Inferred:** the mesh's own setting only | `> <MHz>,<kHz 3 dp>,<sf>,<cr>` / `OK - reboot to apply`, `Error, invalid radio params` | Saved; **applies at the next reboot**. **Danger:** after it, the repeater is on another channel than the admin. | Radio frequency, bandwidth, spreading factor, coding rate. Takes effect after a reboot. |
| `get freq` | admin | – | as above | – | `> <MHz>` | – (`set freq` is serial only: `unknown config: freq …`, `CLI.cpp:604-607`) | The radio frequency in MHz. |
| `get af` / `set af <x>` | admin | Float 0–9, must be a number (`CRP.cpp:81-95`) | 1.0 (`:1027`) | **Inferred:** 0, 1, 2, 9 | `> <x>` / `OK`, `ERROR: af must be 0-9` | Saved. **Inferred:** applies at once (read at each send) | Airtime factor: silence after each send, as a multiple of its airtime. 1 = 50% duty cycle. |
| `get dutycycle` / `set dutycycle <pct>` | admin | Number 1–100; sets af = 100/pct − 1 (`CRP.cpp:97-116`) | 50% (af 1) | **Inferred:** 10, 25, 50, 100 | `> 50.0%` / `OK - <pct>%`, `ERROR: dutycycle must be 1-100` | As `set af` | Share of time the repeater may transmit, in percent. Another view of the airtime factor. |
| `get int.thresh` / `set int.thresh <n>` | admin | `atoi`, no range, 8 bits (`CRP.cpp:118-126`) | 0, off (`:1045`) | **Inferred:** 0, 10, 14 | `> <n>` / `OK` | Saved | **Inferred:** interference threshold: how far above the noise floor the channel counts as busy. 0 = off. |
| `get cad` / `set cad on\|off` | admin | `on`, anything else is off (`CRP.cpp:128-136`) | off (`:1046`) | on, off | `> on\|off` / `OK` | Saved | Listen for LoRa activity in hardware before each transmission. |
| `get radio.rxgain` / `set radio.rxgain on\|off` | admin | as above (`CRP.cpp:138-151`) | on (`:1067-1069`, build) | on, off | `> on\|off` / `OK`, `Error: unsupported` | Saved; applied at once | Boosted receive gain on SX126x radios. |
| `get tx` / `set tx <dBm>` | admin | `atoi` to int8, **no range check** (`CRP.cpp:153-162`); clamped to −9..30 only when old prefs load (`CLI.cpp:116`) | build `LORA_TX_POWER`, fallback 20 (`:21, 1039`) | **Inferred:** 10, 14, 17, 20, 22, within the board's maximum | `> <dBm>` / `OK` | Saved; **applied at once**. **Danger:** too low and the admin may no longer reach it. | Transmit power in dBm. Applied immediately. |
| `get rxdelay` / `set rxdelay <x>` | admin | Float 0–20 (`CRP.cpp:164-177`) | 0, off (`:1028`) | **Inferred:** 0, 3, 5 | `> <x>` / `OK`, `Error, must be 0-20` | Saved | Delay forwarding of weaker floods (base of a curve on signal quality). 0 = off. |
| `get agc.reset.interval` / `set agc.reset.interval <s>` | admin | Int clamped 0–1020, stored in 4 s steps (`CRP.cpp:179-189`) | 0, off (`CLI.h:53`) | **Inferred:** 0, 60, 300 | `> <s>` / `OK - interval rounded to <s>` | Saved | Reset the radio's automatic gain every N seconds. 0 = never. |
| `get path.hash.mode` / `set path.hash.mode <0-2>` | admin | 0, 1 or 2 (`CRP.cpp:191-205`) | 0 (`CLI.h:77`) | 0, 1, 2 | `> <n>` / `OK`, `Error, must be 0,1, or 2` | Saved; floods it starts use `n+1`-byte hashes | Size of each hop's hash in floods it starts: 0 = 1 byte, 1 = 2, 2 = 3. |
| `get multi.acks` / `set multi.acks <n>` | admin | `atoi` (`CRP.cpp:207-215`) | 0 (`CLI.h:47`) | 0, 1 | `> <n>` / `OK` | Saved. **Inferred:** unused by a repeater | Extra copies of each acknowledgement (a client setting). |
| `get txdelay` / `set txdelay <x>` | admin | Float 0–2 (`CRP.cpp:217-230`) | 0.5 (`:1029`) | **Inferred:** 0.5, 1, 1.5 | `> <x>` / `OK`, `Error, must be 0-2` | Saved; random wait before re-sending a flood, up to 5 × airtime × x (`repeater/MyMesh.cpp:546-549`) | Random delay before forwarding a flood, as a factor of its airtime. |
| `get direct.txdelay` / `set direct.txdelay <x>` | admin | Float 0–2 (`CRP.cpp:232-245`) | 0.3 (`:1030`) | **Inferred:** 0.2, 0.3, 0.5 | as above | As above, for direct packets | Random delay before forwarding a direct packet. |
| `reboot` | admin | Prefix `reboot` (`CLI.cpp:196-197`) | – | – | **None**: it restarts first | Restart | Restart the repeater. No reply comes back. |
| **Danger:** `poweroff`, `shutdown` | admin | Prefix (`CLI.cpp:194-195`) | – | – | None | Powers off: someone must restart it on site | Switch the repeater off. It stays off until someone powers it on. |
| **Danger:** `clkreboot` | admin | Prefix (`CLI.cpp:198-201`) | – | – | None | Sets its clock to 2024-05-15 and restarts. **Inferred:** its next adverts then look older than the last ones heard, and nodes ignore them until its clock is set. | Reset the clock to 2024 and restart. Rarely what you want. |
| `advert` | admin | Prefix (`CLI.cpp:206-209`) | – | – | `OK - Advert sent` | A flood advert 1.5 s later | Send a flood advert now. |
| `advert.zerohop` | admin | (`CLI.cpp:202-205`) | – | – | `OK - zerohop advert sent` | A one-hop advert 1.5 s later | Send an advert to direct neighbours only. |
| `clock` | admin | (`CLI.cpp:225-228`) | – | – | `HH:MM - D/M/YYYY UTC` | – | Show the repeater's clock. |
| `clock sync` | admin | The command's own timestamp, i.e. the sender's clock (`CLI.cpp:210-220`) | – | – | `OK - clock set: HH:MM - D/M/YYYY UTC` / `ERR: clock cannot go backwards` | Sets its clock forward only | Set the repeater's clock from this device's. |
| `time <epoch>` | admin | Decimal digits (`_atoi`), must be later (`CLI.cpp:229-240`) | – | – | `OK - clock set: …` / `(ERR: clock cannot go backwards)` | Sets its clock | Set the clock to a Unix time, forward only. |
| **Danger:** `start ota` | admin | (`CLI.cpp:221-224`) | – | – | ESP32: `Started: http://<ip>/update` (`ESP32Board.cpp:18-22`); other boards their own text; `Error` | ESP32: opens a Wi-Fi access point `MeshCore-OTA` **with no password** and a firmware upload page. **Inferred:** anyone in Wi-Fi range can flash it until it restarts. | Start a firmware update over Wi-Fi. Anyone nearby could flash it. |
| `neighbors` | admin | (`CLI.cpp:241-242`, `repeater/MyMesh.cpp:1229-1270`) | – | – | Lines `<key prefix 8 hex>:<secs ago>:<snr×4>`, newest first, up to 134 chars; `-none-` | – | List repeaters heard directly, with how long ago and signal quality. |
| `neighbor.remove <hex>` | admin | Hex key prefix (`CLI.cpp:243-253`) | – | – | `OK` / `ERR: bad pubkey` | RAM only | Forget a neighbour by its key prefix. |
| **Danger:** `tempradio <MHz>,<kHz>,<sf>,<cr>,<mins>` | admin | As `set radio`, and minutes > 0 (`CLI.cpp:254-268`) | – | **Inferred:** 5, 15, 30 min | `OK - temp params for <mins> mins` / `Error, invalid params` | Applied 2 s later, back after the minutes, not saved (`repeater/MyMesh.cpp:1146-1155, 1446-1456`) | Try other radio settings for a few minutes. It is unreachable on the old ones meanwhile. |
| **Danger:** `password <pw>` | admin | Up to 15 chars (16-byte buffer); must differ from the guest and read-only ones (`CLI.cpp:269-280`) | build `ADMIN_PASSWORD`, fallback `password` (`repeater/MyMesh.cpp:34-35, 1034`) | – | `password now: <pw>` / `Error, must differ from guest and ro passwords` | Saved. **The reply repeats the password.** An admin already in the list can still log in with an empty password (§2.2). | Change the admin password. Keep it safe: it is the key to the repeater. |
| `clear stats` | admin | Prefix (`CLI.cpp:281-283`) | – | – | `(OK - stats reset)` | Counters reset (`repeater/MyMesh.cpp:1328-1332`) | Reset the packet and airtime counters. |
| `ver` | admin | Prefix (`CLI.cpp:291-292`) | – | – | `v1.19.0 (Build: 3 Dec 2026)` | – | Firmware version and build date. |
| `board` | admin | Prefix (`CLI.cpp:293-294`) | – | – | Manufacturer/board name | – | The hardware model. |
| `power` | admin | Exact (`CLI.cpp:295-307`) | – | – | `batt:<mV> mV usb:<yes\|no\|n/a> solar_chg:<…> ext:<yes\|no> charger:<yes\|no>` | – | Battery voltage and power sources. |
| `sensor get <key>` / `sensor set <key> <value>` | admin | Key and value separated by a space (`CLI.cpp:308-326`) | per board | – | `> <value>`, `null` / `ok`, `can't find custom var` | **Inferred:** not saved (not `savePrefs`) | Read or change a board sensor setting. |
| `sensor list [<start>]` | admin | Optional start index (`CLI.cpp:327-359`) | – | – | `<n> vars` then `<name>=<value>` lines, `... next:<i>` when paged; `no custom var` | – | List the board's sensor settings. |
| `powersaving` / `powersaving on\|off` | admin | (`CLI.cpp:402-425`) | off (`CLI.h:62`) | on, off | `on`/`off` / ESP32 `on - After 2 minutes`, nRF52 `on - Immediate effect`, `Bridge not supported`, `Board not supported`; `off` | Saved | **Inferred:** let the repeater sleep between packets to save battery. |
| `log start` / `log stop` / `log erase` | admin | Prefix (`CLI.cpp:426-434`) | off | – | `   logging on` / `   logging off` / `   log erased` | Logging appends every packet to `/packet_log` on its flash (`repeater/MyMesh.cpp:614-641`). **Inferred:** fills the flash if left on. Reading the log (`log`) is serial only: `Unknown command`. | Record packets to the repeater's flash, stop, or erase the record. |
| **Danger:** `erase` | **serial only** | (`CLI.cpp:288-290`) | – | – | Remotely: `Unknown command` | On the console it formats the file system | Erase all settings. Only from the repeater's USB console. |
| `stats-core`, `stats-radio`, `stats-packets` | **serial only** | (`CLI.cpp:438-443`) | – | – | Remotely: `Unknown command` | – | Counters, on the USB console only. Use the status request instead. |
| `get allow.read.only` / `set allow.read.only on\|off` | admin | `on`, else off (`CLI.cpp:452-455, 700-701`) | off | on, off | `> on\|off` / `OK` | Saved. **Unused by a repeater:** only the room server reads it (`room/MyMesh.cpp:352`). | A room server setting, with no effect on a repeater. |
| `get flood.advert.interval` / `set flood.advert.interval <h>` | admin | Hours: 0 (off) or 3–168 (`CLI.cpp:456-465, 702-703`) | 47 (`:1041`) | **Inferred:** 0, 12, 24, 47, 168 | `> <h>` / `OK`, `Error: interval range is 3-168 hours` | Saved; timer restarted | How often it sends a flood advert across the mesh, in hours. 0 = never. |
| `get advert.interval` / `set advert.interval <min>` | admin | Minutes: 0 (off) or 60–240, stored halved (`CLI.cpp:466-475, 704-705`) | 2 min on a new install (`:1040`), **0 after the first save** (above) | **Inferred:** 0, 60, 120, 240 | `> <min>` / `OK`, `Error: interval range is 60-240 minutes` | Saved; timer restarted | How often it advertises to direct neighbours, in minutes. 0 = never. |
| `get advert.loc` / `set advert.loc none\|share\|prefs` (also `gps advert [none\|share\|prefs]` with GPS) | admin | One of three words (`CLI.cpp:476-491, 706-719`; `:371-400`) | prefs (`:1061`) | none, prefs, share | `> none\|prefs\|share` / `OK`, `Error, invalid policy` | Saved. **Danger (privacy):** `share` (GPS fix) or `prefs` (stored lat/lon) puts a position in every advert. | Whether its adverts carry a position: none, the stored one, or the GPS fix. |
| **Danger:** `get guest.password` / `set guest.password <pw>` | admin | Up to 15 chars; may be empty; must differ from the others (`CLI.cpp:492-501, 720-721`) | **empty** (`CLI.h:270`): an empty password logs anyone in as guest | – | `> <pw>` / `OK`, `Error, must differ from admin and ro passwords` | Saved | The guest password. Guests may read status, neighbours and base telemetry. |
| `get ro.password` / `set ro.password [<pw>]` | admin | Up to 15 chars; no value clears it (`CLI.cpp:502-511, 722-723`) | empty, off (`CLI.h:271`) | – | `> <pw>` / `OK`, `Error, must differ from admin and guest passwords` | Saved | Read-only password (v1.19.0): status, telemetry, neighbours, no commands. Empty = off. |
| **Danger:** `set prv.key <128 hex>` | admin | 64-byte private key in hex, validated (`CLI.cpp:512-524`) | – | – | `OK, reboot to apply! New pubkey: <64 hex>` / `Error, bad key` | Identity saved; a new node after reboot. **Inferred:** clients must log in again under its new key, and its old contacts no longer find it. `get prv.key` is serial only: remotely `??: prv.key` (`:724-728`). | Replace the repeater's identity key. It becomes a different node. |
| `get name` / `set name <name>` | admin | Up to 31 chars, none of `[ ] \ : , ? *` (`CLI.cpp:22-28, 525-532, 729-730`) | build `ADVERT_NAME`, fallback `repeater` (`:25, 1031`) | – | `> <name>` / `OK`, `Error, bad chars` | Saved; in the next advert | The repeater's name in adverts. |
| **Danger:** `get repeat` / `set repeat on\|off` | admin | `off`, else on (`CLI.cpp:533-536, 731-732`) | on (`disable_fwd` 0) | on, off | `> on\|off` / `OK - repeat is now ON\|OFF` | Saved; **off stops all forwarding** | Whether it forwards packets. Off makes it a silent listener. |
| `get lat` / `set lat <deg>`, `get lon` / `set lon <deg>` | admin | `atof`, no range (`CLI.cpp:537-546, 733-736`) | 0, none (`:1032-1033`) | none | `> <deg>` / `OK` | Saved. **Danger (privacy):** advertised with `advert.loc prefs`. | The stored position, used when adverts carry the stored position. |
| `get flood.max` / `set flood.max <n>` | admin | 0–64 (`CLI.cpp:565-573, 741-742`) | 64 (`:1042`) | **Inferred:** 8, 16, 32, 64 | `> <n>` / `OK`, `Error, max 64` | Saved; hop limit on floods it forwards (`repeater/MyMesh.cpp:565`) | Do not forward a flood that has travelled more hops than this. |
| `get flood.max.unscoped` / `set flood.max.unscoped <n>` | admin | 0–64 (`CLI.cpp:547-555, 739-740`) | 64 (`:1043`) | **Inferred:** 8, 16, 64 | as above | as above, for floods without a region scope | Hop limit for floods without a region. |
| `get flood.max.advert` / `set flood.max.advert <n>` | admin | 0–64 (`CLI.cpp:556-564, 737-738`) | 8 (`:1044`) | **Inferred:** 4, 8, 16 | as above | as above, for adverts | Hop limit for forwarded adverts. |
| `get owner.info` / `set owner.info <text>` | admin | Up to 119 chars; `\|` stands for a new line (`CLI.cpp:574-583, 743-752`) | empty | – | `> <text, new lines as \|>` / `OK` | Saved; given to anyone by the owner requests (anonymous `02`, logged-in `07`) | Contact text for the repeater's owner. `\|` starts a new line. |
| `get loop.detect` / `set loop.detect off\|minimal\|moderate\|strict` | admin | One of four words (`CLI.cpp:584-603, 753-762`) | minimal (`:1047`) | the four | `> <mode>` / `OK`, `Error, must be: off, minimal, moderate, or strict` | Saved | How strictly it drops floods that already passed through it. |
| `get public.key` | admin | (`CLI.cpp:763-765`) | – | – | `> <64 hex>` | – | The repeater's public key. |
| `get role` | admin | (`CLI.cpp:766-767`) | – | – | `> repeater` | – | The firmware's role. |
| `get bridge.type`; with a bridge build also `get/set bridge.enabled on\|off`, `bridge.delay <0-10000 ms>`, `bridge.source rx\|tx`, `bridge.baud <9600-115200>`, `bridge.channel <1-14>`, `bridge.secret <s>` | admin | (`CLI.cpp:609-656, 768-795`) | enabled, 500 ms, tx, 115200, 1, a fixed secret (`:1050-1056`) | – | `> rs232\|espnow\|none`; `> …` / `OK`, `Error: …`. Without a bridge: `unknown config: bridge.…` / `??: bridge.…` | Saved; bridge restarted | Settings of a serial or ESP-NOW bridge, on builds that have one. |
| `get bootloader.ver` | admin | (`CLI.cpp:796-806`) | – | – | nRF52: `> <ver>`; else `Error: unsupported` | – | Bootloader version (nRF52 only). |
| `get adc.multiplier` / `set adc.multiplier <x>` | admin | `atof`, **no range check here** (`CLI.cpp:657-669, 807-813`) | 0, the board's own (`:1063`) | 0 | `> <x.xxx>`, `Error: unsupported` / `OK - using default board multiplier`, `OK - multiplier set to <x.xxx>`, `Error: unsupported` | Saved | Calibrate the battery reading. 0 = the board's default. |
| `get pwrmgt.support`, `get pwrmgt.source`, `get pwrmgt.bootreason`, `get pwrmgt.bootmv` | admin | (`CLI.cpp:815-836`) | – | – | `> supported\|unsupported`, `> external\|battery`, `> Reset: …; Shutdown: …`, `> <mV> mV`; `ERROR: Power management not supported` | – | Power-management details (nRF52 boards). |
| `get extra.sf` / `set extra.sf <sf> [<sf> <sf>]` | admin | LR2021 builds only (`CLI.cpp:670-691, 837-844`) | none | – | `<sf>,…`, `No extra SF configured` / `OK - extra SFs set`, `Invalid extra SF config` | Saved | Extra spreading factors to listen on (LR2021 radios). |
| `gps` | admin | Exact (`GPS.cpp:82-116`) | – | – | `> on, <active\|inactive\|waiting\|off(hw)>, <n sats <age> ago\|no fix>, <continuous\|periodic (<n>s)>`, `> off, <mode>`, `Error, gps provider not found` | – | GPS state. |
| `gps on` / `gps off` | admin | (`GPS.cpp:174-188`) | off (`:1059`) | on, off | `OK` / `Error, gps toggle not found` | Saved | Switch the GPS on or off. |
| `gps once [-s]` | admin | `-s` also syncs the clock (`GPS.cpp:147-172`) | – | – | `OK - turning on and acquiring\|waking gps\|gps already on`, errors | One acquisition | Take one GPS fix now. |
| **Danger:** `gps fix` | admin | (`GPS.cpp:118-145`) | – | – | `> No fix…` / `> Fix (<n> sat): <position>` | – (**privacy:** replies with the position) | The last GPS position. |
| `gps period [<dur>]` | admin | Duration `N`, `Ns`, `Nm`, `Nh`, `Nd` (`GPS.cpp:68-79, 190-208`); setting it also turns the GPS on | 0, continuous (`CLI.h:66`) | **Inferred:** 0, 5m, 15m, 1h | `> <s>`, `> 0 (continuous)` / `OK`, `Error, invalid gps period` | Saved | How often to take a fix. 0 = keep the GPS on. |
| `gps firstfix [<dur>]` | admin | Duration, at most 86400 s (`GPS.cpp:210-233`) | the build's (`CLI.h:68`) | **Inferred:** 0, 2m, 5m | `> <s>`, `> 0 (no limit)` / `OK`, `Error, invalid first fix timeout` | Saved | Give up on a first fix after this long. 0 = never. |
| `gps sync` | admin | (`GPS.cpp:235-243`) | – | – | `OK` / `Error, gps provider not found` | **Inferred:** clock set at the next fix | Set the clock from the GPS. |
| `gps fix_stats` | admin | (`GPS.cpp:245-260`) | – | – | `> ttf:<last>/<max> ok:<n> miss:<n>` | – | Time-to-fix statistics. |
| `gps guard [on\|off\|accept]`, `gps fence [<m>]`, **Danger:** `gps ref` | admin | Fence 0–20000000 m (`GPS.cpp:262-306`); `GPS_GUARD` builds | guard on, fence the build's (`CLI.h:67-69`) | – | `> <status>` / `OK`, `OK - clock set from GPS`, `Error, gps guard not supported`, …; `gps ref` replies the reference position | Saved | Checks GPS fixes and times against a trusted reference. `gps ref` reveals the position. |
| `gps diag` | admin | (`GPS.cpp:308-319`) | – | – | `> req:<0\|1> <diagnostics>` | – | GPS receiver diagnostics. |
| **Danger:** `gps setloc` | admin | GPS builds (`CLI.cpp:365-370`) | – | – | `OK` | Saved: the current fix becomes the stored position (**privacy**) | Store the current GPS fix as the repeater's position. |
| `region` | admin | (`CLI.cpp:922-923`) | wildcard only | – | The region tree, up to 160 chars | – | Show the regions this repeater knows. |
| `region def <name>[\|<jump>] …` | admin | Space-separated segments from the wildcard (`CLI.cpp:905-918, 882-900`) | – | – | The tree / `Err - empty def`, `Err - put failed: …`, `Err - unknown jump: …` | RAM until `region save` | Define a chain of regions in one line. |
| **Danger:** `region load` | admin | (`CLI.cpp:924-925`, `repeater/MyMesh.cpp:1283-1288, 1335-1368`) | – | – | None per line; `OK - loaded <n> regions` after a blank line | **Every following command line is read as a region definition** (indented names, `F` = flood allowed) **until a blank one** (a single space will do): commands sent meanwhile are swallowed | Enter regions line by line. Send a blank line to finish. |
| `region save` | admin | (`CLI.cpp:926-930`) | – | – | `OK` / `Err - save failed` | Saves the regions and the prefs | Save the region table to flash. |
| `region allowf <name>` / `region denyf <name>` | admin | Name prefix (`CLI.cpp:931-946`) | new regions: allowed | – | `OK` / `Err - unknown region` | RAM until saved; whether floods scoped to it are forwarded | Allow or deny forwarding floods scoped to a region. |
| `region get <name>` | admin | (`CLI.cpp:947-958`) | – | – | ` <name> (<parent>) <F or nothing>` / `Err - unknown region` | – | Show one region and whether floods are allowed. |
| `region home [<name>]` | admin | (`CLI.cpp:959-969`) | `*` | – | ` home is now <name>` / ` home is <name\|*>` | RAM until saved | The repeater's home region. |
| `region default [<name>\|<null>]` | admin | Creates the region if missing (`CLI.cpp:970-993`) | `<null>` | – | ` default scope is now <name>` / ` default scope is <name\|<null>>`, `Err - region table full` | **Saved at once**; scope of its own floods and replies | The region its own floods and replies are scoped to. |
| `region put <name> [<parent>]` | admin | (`CLI.cpp:994-1006`) | – | – | `OK - (flood allowed)` / `Err - unknown parent`, `Err - unable to put` | RAM until saved | Add a region, under a parent. |
| `region remove <name>` | admin | Exact name (`CLI.cpp:1007-1017`) | – | – | `OK` / `Err - not empty`, `Err - not found` | RAM until saved | Remove a region with no children. |
| `region list allowed\|denied` | admin | (`CLI.cpp:1018-1036`) | – | – | Names, or `-none-`; `Err - use 'allowed' or 'denied'` | – | List regions whose floods are forwarded, or not. |
| **Danger:** `setperm <hex key> <perms>` | admin | Full 64-hex key to add or change; a prefix is enough to remove; perms `atoi`, role in bits 0–1 (`repeater/MyMesh.cpp:1378-1399`, `ACL.cpp:128-152`) | – | 3 admin, 1 read-only, 0 remove | `OK` / `Err - bad params`, `Err - invalid params`, `Err - bad pubkey` | Saved 5 s later. Role 0 **deletes** the entry: `setperm <own key> 0` locks yourself out. | Grant a node admin or read-only rights by its key, or remove it (0). |
| `get acl` | **serial only** | (`repeater/MyMesh.cpp:1400-1410`) | – | – | Remotely: `??: acl` | – | Use the access-list request (`05`) instead. |
| `discover.neighbors` | admin | No options (`repeater/MyMesh.cpp:1411-1419`) | – | – | `OK - Discover sent` / `Err - discover.neighbors has no options` | Sends a one-hop discovery; answers fill the neighbour table (`:977`) | Ask nearby repeaters to answer, to refresh the neighbour list. |
| Board commands (e.g. Heltec V4 `get/set radio.fem.rxgain`) | admin | The board's hook, tried before the common commands (`CLI.cpp:189-192`) | per board | – | per board | per board | Settings particular to the hardware. |

The table has 85 rows. 18 of them carry a **Danger** mark, in the command or its side effects; some say "(privacy)". The ones that can cut the admin off or destroy something:
- `set radio` and `tempradio` (another channel);
- `set tx` (too low);
- `set repeat off`;
- `password` (and its echo);
- `setperm … 0`;
- `set prv.key`;
- `poweroff`/`shutdown`;
- `clkreboot`;
- `start ota` (open Wi-Fi flashing);
- `region load` (swallows commands);
- `erase` (serial only);
- an empty `guest.password`.

`gps fix`, `gps ref`, `gps setloc`, `set lat/lon` and `set advert.loc` expose or advertise a position.

### 3. Every refused command, byte by byte

Each entry is in section 3's format, at the pin; v1.19.0 changes none of them. "Guard" is the handler's `if`: when it fails, the reply is `01 01`. Ours answered every one of them `01 01` until M7 step 2 (Q323, Q324, Q306, Q440); steps 2 and 3 answer them all (Q460–Q490), the PIN and the tuning's SET apart, and the key with `0F`: how ours differs is in section 8. The last two lines of each entry say what implementing it needed:
- **Layer**: *protocol* (lib/companion and the `Device` only), *mesh* (lib/mesh, `MeshNode`), or *device* (radio, flash, the key, the board).
- **Vendored**: upstream files the work would need that lib/meshcore_upstream lacks.

#### 3.1 CMD_SET_RADIO_PARAMS (11, 0x0B) → OK / ERR 06
`MyMesh.cpp:1424-1459`. **No guard**: a frame shorter than 11 bytes reads stale bytes (quirk 2).

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x0B` |
| 1 | 4 | freq uint32 LE, **kHz**, 150000–2500000 |
| 5 | 4 | bw uint32 LE, **Hz**, 7000–500000 |
| 9 | 1 | sf, 5–12 |
| 10 | 1 | cr, 5–8 |
| 11 | 1 | Optional (v9+): `repeat`, client repeat on/off |

- `repeat` non-zero and freq not in the allowed list (`CMD_GET_ALLOWED_REPEAT_FREQ`): **ERR 06**.
- Any value out of range: **ERR 06**.
- Otherwise the prefs are saved, **the radio is retuned at once** (`radio_driver.setParams`), and the reply is **OK**. Nothing goes on air.
- `js` sends it without byte 11 (`js:124-132`).
- Layer: **device** (radio, and Settings own it: Q323). Vendored: none.

#### 3.2 CMD_SET_RADIO_TX_POWER (12, 0x0C) → OK / ERR 06
`MyMesh.cpp:1460-1469`. **No guard**: `0C` alone reads a stale byte 1.
- Request: `0C <dBm int8>`.
- `dBm < -9` or `> MAX_LORA_TX_POWER`: **ERR 06**.
- Otherwise it is saved, **applied at once** (`setTxPower`), and the reply is **OK**.
- Layer: **device**. Vendored: none.

#### 3.3 CMD_SET_ADVERT_LATLON (14, 0x0E) → OK / ERR 06
Section 3.16. Ours refused it until M7 step 3 (Settings own the position, Q323); then Q483 (section 8).
- Layer: **device** (Settings' position).
- **It sets the position upstream's adverts carry** when `advert_loc_policy` is 1.

#### 3.4 CMD_SHARE_CONTACT (16, 0x10) → OK / ERR 02 / ERR 03
`MyMesh.cpp:1359-1370`, `BCM.cpp:570-582`. **No guard**: the key is read from `[1..32]` whatever the length.
- Request: `10 <pubkey 32>`. Unknown contact: **ERR 02**.
- It re-sends **that contact's last advert, as received** (the raw packet stored by `putBlobByKey` in `onAdvertRecv`, `BCM.cpp:190`), **zero-hop**, with transport codes `{0, 0}` ("send this nowhere"). Repeaters don't forward it, and don't count its sender as a neighbour (`v1.19.0 repeater/MyMesh.cpp:637-643`).
- No stored advert, or no packet: **ERR 03**. Otherwise **OK**.
- Layer: **mesh**, plus **device** storage. Upstream's companion keeps one file per advert heard, `/bl/<first 8 key bytes hex>`, at most 255 bytes, written on **every** advert received (`DataStore.cpp:559-600`). `BaseChatMesh`'s `getBlobByKey`/`putBlobByKey` are empty by default (`BCM.h:133-134`), and `MeshNode` doesn't override them.
- Vendored: none (`DataStore.cpp` is the example's, not the library's: ours would be our own).

#### 3.5 CMD_EXPORT_CONTACT (17, 0x11) → RESP_CODE_EXPORT_CONTACT (11, 0x0B) / ERR
`MyMesh.cpp:1379-1408`.
- **`11` alone (len < 33): export self.**
  - A fresh self-advert is built: name, plus lat/lon if `advert_loc_policy != NONE`. Its route is set to flood, and it is written raw: `0B <header> <path_len 00> <payload>`.
  - The payload is `pubkey 32 ‖ timestamp 4 ‖ signature 64 ‖ app_data ≤ 32` (`Packet.cpp:52-63`), so the frame is at most 1 + 2 + 132 = 135 bytes.
  - No packet: **ERR 03**.
- **`11 <pubkey 32>`**: that contact's stored advert (3.4), `0B <raw packet as received>`. Not found, or nothing stored: **ERR 02**.
  - A stored advert that came over many hops carries its path: up to 1 + 1 + 64 + 132 = 198 bytes. **Inferred:** past 175 bytes the frame exceeds `MAX_FRAME_SIZE` (176) and `writeFrame` drops it: no reply at all.
- Nothing goes on air.
- `js` reads the rest of the frame as "advert packet bytes" (`js:592-611`). Inferred: the app turns it into a shareable link or QR code.
- Layer: self **mesh** (`createSelfAdvert` and `writeTo`, both vendored); a contact needs the stored adverts (3.4). **The self export carries the position whenever adverts do.** Vendored: none.

#### 3.6 CMD_IMPORT_CONTACT (18, 0x12) → OK / ERR 06
`MyMesh.cpp:1409-1414`, `BCM.cpp:588-601`. Guard: `len > 98` (`2 + 32 + 64`).
- Request: `12 <raw advert packet>`, as `0B` gives it.
- It is parsed (`Packet::readFrom`). If it isn't `PAYLOAD_TYPE_ADVERT`: **ERR 06**. No packet: **ERR 06** too.
- Otherwise its route is set to flood, it is removed from the seen table, and it is **looped back as if received over the radio** (`_pendingLoopback`): the next loop handles it as any advert. Its signature is checked, the contact is added or updated, and the usual pushes follow (`80`, `8A`, `90`).
- Reply **OK** at once, before that check: a forged advert is answered `00` and then dropped.
- Nothing goes on air: a companion doesn't forward adverts.
- Layer: **mesh** (`importContact`, vendored; our node list's rules, Q326). Vendored: none.

#### 3.7 CMD_REBOOT (19, 0x13) → no reply
`MyMesh.cpp:1512-1516`.
- Request: `13 72 65 62 6f 6f 74` (`"reboot"`), matched on 6 bytes with **no length guard**. A shorter frame compares stale bytes.
- Pending contacts are saved, then `board.reboot()`. **No reply.** The app sees the disconnection (`js:188-193`).
- Layer: **device**. Ours already reboots from `RUN_CLI_COMMAND` (Q431). Vendored: none.

#### 3.8 CMD_SET_TUNING_PARAMS (21, 0x15) → OK; CMD_GET_TUNING_PARAMS (43, 0x2B) → RESP_CODE_TUNING_PARAMS (23, 0x17)
`MyMesh.cpp:1470-1487`.
- **SET**: `15 <rx_delay u32> <airtime_factor u32>`, each ×1000.
  - **No guard and no range check.** It stores `rx_delay_base = rx/1000` and `airtime_factor = af/1000`, saves, and always replies **OK**.
  - `airtime_factor` is the duty-cycle factor (`getAirtimeBudgetFactor`). `rx_delay_base` scales the delay before handling a flood by its score (`calcRxDelay`).
- **GET**: `2B` → `17 <rx ×1000 u32> <af ×1000 u32>`, 9 bytes.
- Example: `2b` → `17 00 00 00 00 e8 03 00 00` (rx delay 0, af 1.0).
- Layer: **device**. Our airtime cap is the device's (`lora::airtimeFactor()`, `mesh_node.h:394`; M5 Q305). GET can answer what the device uses. Vendored: none.

#### 3.9 CMD_EXPORT_PRIVATE_KEY (23, 0x17) → RESP_CODE_PRIVATE_KEY (14, 0x0E) or RESP_CODE_DISABLED (15, 0x0F)
`MyMesh.cpp:1528-1536`, `Identity.cpp:128-138`.
- Request: `17`, no guard.
- With `ENABLE_PRIVATE_KEY_EXPORT`: `0E <private key 64>`, 65 bytes. The key is orlp's 64-byte form, which ours keeps too (lib/meshcore_upstream README).
- Without it: `0F`.
- **Upstream's default build enables it** (`platformio.ini:33-34`, "comment these out for more secure firmware"). Every official companion build hands the key to the bonded phone.
- Layer: **device** (the key). Ours: the key never leaves by Bluetooth (Q306); `0F` is the upstream way to say so. Vendored: none.

#### 3.10 CMD_IMPORT_PRIVATE_KEY (24, 0x18) → OK / ERR 06 / ERR 05, or DISABLED
`MyMesh.cpp:1537-1556`, `Identity.cpp:67-110`. Guard: `len >= 65`.
- Request: `18 <private key 64>`.
- Without `ENABLE_PRIVATE_KEY_IMPORT`: `0F`.
- `validatePrivateKey` derives the public key, then refuses with **ERR 06**:
  - a public key starting `00` or `FF`;
  - a key whose key exchange with a fixed test pair doesn't agree both ways;
  - an all-zero shared secret.
- The key is then saved as the identity; a write failure is **ERR 05**.
- On success: **OK**, `self_id` replaced, and contacts reloaded so their shared secrets are recomputed. Nothing goes on air. The next advert carries the new key.
- Layer: **device** (the identity). Vendored: none (`Identity.cpp` and the libsodium port have it).

#### 3.11 CMD_SEND_RAW_DATA (25, 0x19) → OK / ERR 01 / ERR 03 / ERR 06
`MyMesh.cpp:1557-1576`, `Mesh.cpp:589-603`. Guard: `len >= 6`.

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x19` |
| 1 | 1 | `path_len`, encoded (§2.5) |
| 2 | count×size | Path |
| next | ≥ 4 | Payload, up to 184 bytes |

- An invalid `path_len`, `0xFF` (flood) included: **ERR 01** ("flood, not supported (yet)").
- A payload under 4 bytes: **ERR 06**. No packet: **ERR 03**.
- Otherwise **direct** by the given path: `RAW_CUSTOM` (0x0F) with **the payload as given, unencrypted**. Reply **OK**.
- Received: a direct `RAW_CUSTOM` not seen before goes to `onRawDataRecv` and is pushed **`84 <snr×4> <rssi> FF <payload>`**, only while connected (`Mesh.cpp:292-298`, `MyMesh.cpp:832-853`). It is never forwarded (the comment: "don't flood route these (yet)").
- Layer: **mesh** (`createRawData`, `sendDirect`, the `onRawDataRecv` override). **It puts arbitrary bytes on air**, as RAW_PACKET does (Q440). Vendored: none.

#### 3.12 CMD_SEND_STATUS_REQ (27, 0x1B)
Section 2.4. Layer: **mesh** (`sendRequest(type)`, vendored; matching an answer by key). Vendored: none.

#### 3.13 CMD_SIGN_START (33, 0x21) → RESP_CODE_SIGN_START (19, 0x13); CMD_SIGN_DATA (34, 0x22) → OK / ERR; CMD_SIGN_FINISH (35, 0x23) → RESP_CODE_SIGNATURE (20, 0x14) / ERR 04
`MyMesh.cpp:1781-1812`, `MAX_SIGN_DATA_LEN` = 8192 (`:142`), `Identity.cpp:151-153`.
- **START** (`21`, no guard):
  - Reply `13 00 <max len u32 LE>`, i.e. `13 00 00 20 00 00`.
  - Then it **`malloc`s 8 KB** (freeing a previous buffer). The result isn't checked: a failed `malloc` crashes at the next DATA.
- **DATA** (`22 <bytes…>`, guard `len > 1`):
  - Appends. No START first: **ERR 04**. Over 8192 bytes in total: **ERR 03**. Otherwise **OK**.
- **FINISH** (`23`):
  - Ed25519 signature of the whole buffer with the **node's key**: `14 <signature 64>`, 65 bytes. The buffer is freed.
  - No START: **ERR 04**.
- Nothing goes on air.
- `js` `sign()` sends START, then DATA in chunks, then FINISH (`js:2154-2240`). Inferred: used to prove the node's identity to a service.
- Layer: **device** (the key; 8 KB of heap while signing). Vendored: none (`LocalIdentity::sign` and `ed25519_sign` are in the port).

#### 3.14 CMD_SEND_TRACE_PATH (36, 0x24) → SENT, later PUSH_CODE_TRACE_DATA (0x89)
`MyMesh.cpp:1813-1838`, `Mesh.cpp:41-66, 605-618, 693-706`, push `MyMesh.cpp:855-886`. Guard: `len > 10` and `len − 10 < 179`.

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x24` |
| 1 | 4 | `tag` uint32 LE: the app's choice (`js` picks a random one) |
| 5 | 4 | `auth_code` uint32 LE (`js` sends 0; no repeater checks it) |
| 9 | 1 | `flags`: bits 0–1 = `path_sz`, each hash is `1 << path_sz` bytes (v1.11+) |
| 10 | n | The hashes of the repeaters to go through, in order, **out and back** (Inferred: the app lists the path there and its reverse) |

- `n` not a multiple of the hash size, or more than 64 hashes: **ERR 06**. No packet: **ERR 03**.
- Otherwise:
  - On air: `TRACE` (0x09), **direct**, `path_len 0`, payload `tag 4 ‖ auth 4 ‖ flags 1 ‖ hashes n`.
  - Reply: `06 00 <tag 4> <timeout u32>`, the timeout for `n >> path_sz` hops (direct formula).
- **Each repeater** whose hash is next in the list (at offset `path_len << path_sz`) and that forwards:
  - appends **its receive SNR×4 as one byte to the packet's path** (not its hash);
  - re-sends it direct after its direct delay (`Mesh.cpp:56-63`).
- **Any node** that hears it once the list is exhausted calls `onTraceRecv`: the app's own radio when the last hop comes back to it, and any other node in range too.
- The companion pushes:

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x89` |
| 1 | 1 | Reserved, 0 |
| 2 | 1 | `path_len`: the number of **hash bytes** (n) |
| 3 | 1 | `flags` |
| 4 | 4 | `tag` |
| 8 | 4 | `auth_code` |
| 12 | n | The hashes |
| 12+n | n >> path_sz | One SNR×4 (int8) per hop |
| last | 1 | This node's SNR×4 for the last hop |

- Dropped if `12 + n + (n >> path_sz) + 1 > 176`. Only sent while connected; not queued.
- `js` matches it by `tag` (`js:2243-2305`), so the pushes for other nodes' traces are ignored.
- Our node is never a hop (it doesn't forward, so `allowPacketForward` is false). It can be the end.
- Example: one repeater `5a`, out and back, tag `0x01020304`:
  ```
  24 04 03 02 01 00 00 00 00 00 5a 5a
  → 06 00 04 03 02 01 <timeout>
  → 89 00 02 00 04 03 02 01 00 00 00 00 5a 5a 1c 18 1e
  ```
  (SNR 7, 6, then 7.5 dB at us).
- Layer: **mesh** (`createTrace` + `sendDirect`, and an `onTraceRecv` override in `MeshNode`). Airtime: one packet per hop, both ways. Vendored: none.

#### 3.15 CMD_SET_DEVICE_PIN (37, 0x25) → OK / ERR 06
Section 1.4 (`MyMesh.cpp:1839-1852`).
- Request: `25 <pin u32 LE>`, guard `len >= 5`.
- 0 or 100000–999999 is saved and answered **OK**, used from the next boot. Anything else: **ERR 06**.
- Layer: **device**. Ours shows a random PIN on the screen (Q322). Vendored: none.

#### 3.16 CMD_GET_CUSTOM_VARS (40, 0x28) → RESP_CODE_CUSTOM_VARS (21, 0x15); CMD_SET_CUSTOM_VAR (41, 0x29) → OK / ERR 06
`MyMesh.cpp:1853-1892`.
- **GET** (no guard): `15 <name>:<value>,<name>:<value>…`, ASCII, no NUL. Writing stops once past 140 bytes.
  - Built from the board's `SensorManager` settings: for example `gps:1` and `gps_interval:…` on GPS boards.
  - **A board without sensor settings answers `15` alone.**
- **SET** (`29 <name>:<value>`, guard `len >= 4`):
  - No `:`, or the setting is refused: **ERR 06**.
  - `gps` and `gps_interval` are also saved in prefs. Otherwise **OK**.
- Layer: **device** (our GNSS, its own settings). Vendored: none needed: `SensorManager.h` isn't vendored, and ours wouldn't use it.

#### 3.17 CMD_FACTORY_RESET (51, 0x33) → (OK) then reboot / ERR 05
`MyMesh.cpp:1965-1977`.
- Request: `33 72 65 73 65 74` (`"reset"`), matched on 5 bytes, **no length guard**.
- The serial interface is disabled first ("Phone app disconnects before we can send OK frame"), so **the reply is in practice never delivered**. The file system is formatted (contacts, channels, prefs, the identity).
- OK, then a reboot 1 s later, or **ERR 05** if the format failed (also undelivered, inferred).
- Layer: **device** (the card and flash). It erases the identity: the next boot makes a new key (inferred from upstream's first boot). Vendored: none.

#### 3.18 CMD_SEND_PATH_DISCOVERY_REQ (52, 0x34) → SENT, later PUSH_CODE_PATH_DISCOVERY_RESPONSE (0x8D)
`MyMesh.cpp:1651-1679, 779-808`. Guard: `[1] == 0` and `len >= 34`.
- Request: `34 00 <pubkey 32>`. Unknown key: **ERR 02**. No packet: **ERR 03**.
- On air: a **telemetry request, forced flood** (the contact's path is ignored for this send): REQ plaintext `<tag 4> 03 fe 00 00 00 <random 4>`. `0xFE` is the inverse mask: base only.
- `clearPendingReqs()`; `pending_discovery = tag`. Reply `06 01 <tag 4> <timeout 4>`.
- The target answers **in a PATH return** (it came flood). The companion matches the tag in `onContactPathRecv` and pushes:

| Off | Size | Field |
|---|---|---|
| 0 | 1 | `0x8D` |
| 1 | 1 | Reserved, 0 |
| 2 | 6 | Key prefix |
| 8 | 1 | `out_path_len` (encoded): the path **to** it |
| 9 | bytes | Out path |
| next | 1 | `in_path_len` (encoded): the path the answer **came** by |
| next | bytes | In path |

- The telemetry in it is discarded, the contact's stored path is **not** updated, and no reciprocal path is sent (`return false`).
- An invalid path length drops it. Not queued.
- **Only a node that answers base telemetry to us can be discovered**:
  - a companion that allows us `0x02`;
  - a repeater only if we are in its access list (2.1).
- Layer: **mesh** (`sendRequest(data)` with the path forced to flood, and an `onContactPathRecv` override; both vendored). Vendored: none.

#### 3.19 CMD_SET_PATH_HASH_MODE (61, 0x3D) and CMD_SEND_RAW_PACKET (65, 0x41)
"From protocol v10 to v14" (b). Refused by Q440.
- SET_PATH_HASH_MODE: **mesh** (every flood we start).
- RAW_PACKET: **mesh** (`tryParsePacket` + `sendPacket`), arbitrary bytes on air.
- Vendored: none.

#### 3.20 CMD_SEND_LOGIN (26) to a repeater
Section 2.2. Ours: **mesh** (lift the room-only check in `MeshNode::login`, match the answer, and keep or not the password). Vendored: none.

### 4. Pushes we didn't send (until M7 steps 2 and 3)

| Push | Layout | When upstream sends it | Ours |
|---|---|---|---|
| `0x88` PUSH_CODE_LOG_RX_DATA | `88 <snr×4 int8> <rssi int8> <raw packet>`. The raw bytes are exactly what the radio received: header, transport codes, path_len, path, payload, still encrypted. At most 173 bytes; longer is not pushed. | For **every** packet the radio receives, before parsing, whether or not it is for us, a duplicate, or invalid. Only while connected (`Dispatcher.cpp:196-199` → `MyMesh.cpp:291-302`). | From M7 step 2 (Q480, section 8). `logRxRaw` is a Dispatcher hook we have (`Dispatcher.h:159`), so it is **mesh layer only**. |
| `0x84` PUSH_CODE_RAW_DATA | `84 <snr×4> <rssi> FF <payload>` | A direct `RAW_CUSTOM` packet (3.11) | From M7 step 3 (Q490), while connected; never queued, and dropped when longer than a frame |
| `0x86` PUSH_CODE_LOGIN_FAIL | `86 00 <key prefix 6>` | Only when the login's contact answers with something other than OK (2.2). Never on a wrong password. | Ours sends it for a room's refusal (M6) |
| `0x87` PUSH_CODE_STATUS_RESPONSE | 2.4 | Answer to 27 | From M7 step 2 (Q478) |
| `0x89` PUSH_CODE_TRACE_DATA | 3.14 | A trace ends within earshot | From M7 step 2 (Q479) |
| `0x8D` PUSH_CODE_PATH_DISCOVERY_RESPONSE | 3.18 | Answer to 52 | From M7 step 2 (Q479) |
| `0x85` PUSH_CODE_LOGIN_SUCCESS, 14-byte form | 2.2 | Every new-style login answer | From M7 step 2 (Q464); the 8-byte form before (section 8) |

What uses them (inferred: `js` and `py` parse all of these; the app's screens aren't public):
- **The RX log**: `js` emits `LogRxData` with `lastSnr`, `lastRssi` and `raw` (`js:476-482`). `py` decodes the packet header from it. Inferred: the app's "RX log" or packet-sniffer screen shows these, and is empty without them.
  - Volume: one frame per packet heard. On a busy mesh that is several per second, against upstream's 4-frame outbound queue paced at 60 ms (§1.3). Inferred: under load it crowds out other frames, which upstream drops silently.
- **Trace and path discovery** are on-demand screens: no push, no result.
- **Status** (`87`): the repeater status screen, if the app uses 27 (2.4).

### 5. Limits and risks on our device

**RAM** (we run `MAX_CONTACTS=24`, `MAX_GROUP_CHANNELS=8`, `MAX_CONNECTIONS=1`; 75.7 KB free at idle, M7 step 1):
- **SIGN_START mallocs 8 KB** and keeps it until FINISH or the next START (upstream doesn't check the result). A smaller `MAX_SIGN_DATA_LEN` is allowed: START tells the app the maximum (`13 00 <len>`). Ours: 2 KB from M7 step 3 (Q488), checked, and freed when the app goes away too.
- **Stored adverts** for SHARE/EXPORT: upstream keeps one file per contact ever heard, up to 255 bytes, written on every advert. On our card: about 24 × ≤ 198 bytes, and a card write per advert heard. In RAM: ≈ 4.8 KB.
- **Pending requests**: upstream has one slot for each kind; ours, 8 by tag plus one login. No change is needed for status, trace or discovery: one more tag kind each.
- `MAX_CONNECTIONS=1` doesn't matter: no current server asks for keep-alive (2.3).
- **The node list** (24) must hold the repeater being administered; eviction loses it (2.7, item 7).

**Airtime** (our 10% cap, M5 Q305):
- A login, status or request is one packet, plus a PATH back when it went flood.
- A trace is one packet per hop each way, sent by the repeaters, not us.
- Path discovery is always a flood.
- An RX log costs no airtime.

**Arbitrary bytes on air**:
- SEND_RAW_DATA (25): any payload of 4 bytes or more, unencrypted, direct by any path.
- SEND_RAW_PACKET (65): any packet (Q440).
- SEND_TRACE_PATH (36): any list of hashes; repeaters forward it hop by hop.
- SHARE_CONTACT (16): replays another node's signed advert, one hop.
- IMPORT_CONTACT (18): nothing on air, but it feeds any signed advert into the node list.

**The key and the position**:
- EXPORT_PRIVATE_KEY (23) gives the key away, and upstream's default build allows it.
- IMPORT_PRIVATE_KEY (24) and FACTORY_RESET (51) replace or erase the identity.
- SIGN (33–35) signs anything with the node's key, so the phone can make anything look signed by the node (inferred: no format check).
- EXPORT_CONTACT self (17), the repeater CLI's `gps fix`, `gps ref`, `get lat/lon` and `set advert.loc`, and GET_CUSTOM_VARS (GPS state) carry or reveal a position.

**Clock**: our timestamps fall back to seconds since start (2.7, item 3). A repeater that has seen our real time drops every later login, request and command as a replay until our clock is real again. v1.19.0 keeps a separate counter for requests, but logins and CLI still share one.

**Scope**: our floods go unscoped (Q439). **Inferred:** a mesh whose repeaters deny unscoped floods (`region denyf *`) never relays our first, flooded login or request. The repeater itself answers anything addressed to it, scoped or not (`v1.19.0 repeater/MyMesh.cpp:553-568`: region only gates forwarding). Once a path is known, requests go direct and scope no longer matters.

**Repeater v1.19.0 text rules**:
- A CLI command must be valid UTF-8 without control characters (except tab, LF, CR), or it is dropped with only `ERR_EVENT_DIAG1` in its status.
- A command identical to one of its own recent replies is refused.
- A reply longer than 162 bytes is never sent (CLI table notes).

**No reply by design**: REBOOT (19), FACTORY_RESET (51), a wrong password (26), and CLI retries. The app must rely on its timeout.

### Summary: every command left

"Risk" is what a decision has to weigh. Layers: *protocol* = lib/companion and the `Device`; *mesh* = lib/mesh; *device* = radio, flash, card, key, board. None needs a file lib/meshcore_upstream lacks. The table is upstream's, as researched for the design round of 2026-12-09; what ours answers since M7 steps 2 and 3 is in section 2.1's last column and section 8.

| Command | Frame → reply | Layer | Vendored files needed | Risk |
|---|---|---|---|---|
| 11 SET_RADIO_PARAMS | `0B <kHz 4> <Hz 4> <sf> <cr> [<repeat>]` → `00` / `01 06` | device | none | Retunes the radio from the phone; no length guard |
| 12 SET_RADIO_TX_POWER | `0C <dBm>` → `00` / `01 06` | device | none | Applied at once; no length guard |
| 14 SET_ADVERT_LATLON | `0E <lat 4> <lon 4> [<alt 4>]` → `00` / `01 06` | device | none | Sets the advertised position |
| 16 SHARE_CONTACT | `10 <key 32>` → `00` / `01 02` / `01 03` | mesh + device | none (own advert store) | Replays a stored advert one hop; a write per advert heard |
| 17 EXPORT_CONTACT | `11 [<key 32>]` → `0B <raw advert>` / `01 02` / `01 03` | mesh (+ device for a contact) | none | Self export carries the position if adverts do; over 175 bytes is dropped |
| 18 IMPORT_CONTACT | `12 <raw advert>` (> 98 bytes) → `00` / `01 06` | mesh | none | Signature checked after the `00` |
| 19 REBOOT | `13 "reboot"` → none | device | none | No reply |
| 21 SET_TUNING_PARAMS | `15 <rx×1000 4> <af×1000 4>` → `00` | device | none | No guard, no range: could lift the airtime cap |
| 43 GET_TUNING_PARAMS | `2B` → `17 <rx×1000 4> <af×1000 4>` | protocol | none | – |
| 23 EXPORT_PRIVATE_KEY | `17` → `0E <key 64>` or `0F` | device | none | **Gives the key away** (Q306) |
| 24 IMPORT_PRIVATE_KEY | `18 <key 64>` → `00` / `01 06` / `01 05` or `0F` | device | none | Replaces the identity |
| 25 SEND_RAW_DATA | `19 <path_len> <path> <payload ≥4>` → `00` / `01 01` / `01 03` / `01 06`; RX `84` | mesh | none | **Arbitrary bytes on air**, unencrypted |
| 26 SEND_LOGIN (repeater) | `1A <key 32> <pw>` → `06 <flood> <key[0..3]> <timeout>`; later `85` (14 B) / `86` / nothing | mesh | none | Password handling; our clock must be real |
| 27 SEND_STATUS_REQ | `1B <key 32>` → `06 <flood> <tag> <timeout>`; later `87 00 <prefix 6> <stats 56>` | mesh | none | Answer matched by key prefix |
| 33/34/35 SIGN_* | `21` → `13 00 <max 4>`; `22 <data>` → `00` / `01 03` / `01 04`; `23` → `14 <sig 64>` / `01 04` | device | none | 8 KB heap; signs anything with the node key |
| 36 SEND_TRACE_PATH | `24 <tag 4> <auth 4> <flags> <hashes>` → `06 00 <tag> <timeout>`; later `89` | mesh | none | Any hash list; airtime is the repeaters' |
| 37 SET_DEVICE_PIN | `25 <pin 4>` → `00` / `01 06` | device | none | Conflicts with the random, displayed PIN (Q322) |
| 40 GET_CUSTOM_VARS | `28` → `15 <name:value,…>` | device | none | GPS state |
| 41 SET_CUSTOM_VAR | `29 <name>:<value>` → `00` / `01 06` | device | none | Switches the GNSS from the phone |
| 51 FACTORY_RESET | `33 "reset"` → (`00`, undelivered) then reboot / `01 05` | device | none | Erases everything, the identity included |
| 52 SEND_PATH_DISCOVERY_REQ | `34 00 <key 32>` → `06 01 <tag> <timeout>`; later `8D` | mesh | none | Always a flood |
| 61 SET_PATH_HASH_MODE | `3D 00 <mode>` → `00` / `01 06` | mesh | none | Changes every flood we start (Q440) |
| 65 SEND_RAW_PACKET | `41 <prio> <raw packet>` → `00` / `01 03` / `01 06` | mesh | none | **Any packet on air** (Q440) |
| Push `88` LOG_RX_DATA | `88 <snr> <rssi> <raw>` | mesh | none | One Bluetooth frame per packet heard |
| Push `85`, 14-byte form | `85 <admin> <prefix 6> <clock 4> <perms> <level>` | mesh | none | – |
