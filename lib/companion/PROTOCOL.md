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
| 11 | 0x0B | CMD_SET_RADIO_PARAMS | |
| 12 | 0x0C | CMD_SET_RADIO_TX_POWER | |
| 13 | 0x0D | CMD_RESET_PATH | ✔ |
| 14 | 0x0E | CMD_SET_ADVERT_LATLON | ✔ |
| 15 | 0x0F | CMD_REMOVE_CONTACT | ✔ |
| 16 | 0x10 | CMD_SHARE_CONTACT | |
| 17 | 0x11 | CMD_EXPORT_CONTACT | |
| 18 | 0x12 | CMD_IMPORT_CONTACT | |
| 19 | 0x13 | CMD_REBOOT | |
| 20 | 0x14 | CMD_GET_BATT_AND_STORAGE (was GET_BATTERY_VOLTAGE) | ✔ |
| 21 | 0x15 | CMD_SET_TUNING_PARAMS | |
| 22 | 0x16 | CMD_DEVICE_QUERY | ✔ |
| 23 | 0x17 | CMD_EXPORT_PRIVATE_KEY | |
| 24 | 0x18 | CMD_IMPORT_PRIVATE_KEY | |
| 25 | 0x19 | CMD_SEND_RAW_DATA | |
| 26 | 0x1A | CMD_SEND_LOGIN | ✔ |
| 27 | 0x1B | CMD_SEND_STATUS_REQ | |
| 28 | 0x1C | CMD_HAS_CONNECTION | ✔ |
| 29 | 0x1D | CMD_LOGOUT | ✔ |
| 30 | 0x1E | CMD_GET_CONTACT_BY_KEY | ✔ |
| 31 | 0x1F | CMD_GET_CHANNEL | ✔ |
| 32 | 0x20 | CMD_SET_CHANNEL | ✔ |
| 33 | 0x21 | CMD_SIGN_START | |
| 34 | 0x22 | CMD_SIGN_DATA | |
| 35 | 0x23 | CMD_SIGN_FINISH | |
| 36 | 0x24 | CMD_SEND_TRACE_PATH | |
| 37 | 0x25 | CMD_SET_DEVICE_PIN | |
| 38 | 0x26 | CMD_SET_OTHER_PARAMS | |
| 39 | 0x27 | CMD_SEND_TELEMETRY_REQ | |
| 40 | 0x28 | CMD_GET_CUSTOM_VARS | |
| 41 | 0x29 | CMD_SET_CUSTOM_VAR | |
| 42 | 0x2A | CMD_GET_ADVERT_PATH | ✔ |
| 43 | 0x2B | CMD_GET_TUNING_PARAMS | |
| 44–49 | 0x2C–0x31 | *(parked, "potentially for WiFi")* | |
| 50 | 0x32 | CMD_SEND_BINARY_REQ | |
| 51 | 0x33 | CMD_FACTORY_RESET | |
| 52 | 0x34 | CMD_SEND_PATH_DISCOVERY_REQ | |
| 53 | 0x35 | *(not defined)* | |
| 54 | 0x36 | CMD_SET_FLOOD_SCOPE_KEY (v8+) | |
| 55 | 0x37 | CMD_SEND_CONTROL_DATA (v8+) | |
| 56 | 0x38 | CMD_GET_STATS (v8+) | |
| 57 | 0x39 | CMD_SEND_ANON_REQ | |
| 58 | 0x3A | CMD_SET_AUTOADD_CONFIG | |
| 59 | 0x3B | CMD_GET_AUTOADD_CONFIG | |
| 60 | 0x3C | CMD_GET_ALLOWED_REPEAT_FREQ | |
| 61 | 0x3D | CMD_SET_PATH_HASH_MODE | |
| 62 | 0x3E | CMD_SEND_CHANNEL_DATA | |
| 63 | 0x3F | CMD_SET_DEFAULT_FLOOD_SCOPE | |
| 64 | 0x40 | CMD_GET_DEFAULT_FLOOD_SCOPE | |
| 65 | 0x41 | CMD_SEND_RAW_PACKET | |
| 66 | 0x42 | CMD_RUN_CLI_COMMAND (v14+) | |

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

## 8. Where ours differs (lib/companion, M6)

Upstream's behaviour above is what the app was written against. Ours keeps the frames identical and differs only where the device's own rules (M6, Q320–Q327) or a quirk call for it. `test/test_companion` checks each point.

| Upstream | Ours | Why |
|---|---|---|
| `FIRMWARE_VER_CODE` 14 | 10: DEVICE_INFO with every field up to v10 | The commands added after v10 are outside Q324; answering 14 would invite the app to use them. To be checked against the app in step 4. |
| DEVICE_INFO's PIN: the saved one, often 0 | Always 0 | The PIN is random, shown on the device, never set from the app (Q322). |
| The app's contacts: its own table, auto-add configurable | The node list (24), every node heard (Q326); `manual_add_contacts` 0 | One node, two screens (Q320). |
| ADD_UPDATE_CONTACT: adds a contact or replaces every field of one | For a node in the list, only the favourite flag (bit 0 of `flags`, offset 34) is taken, `00`; the same flag (another change) or an unknown key: `01 01` | The node list is the contacts (Q326); a favourite stays on it when it's full, as upstream's (Q336). |
| SET_ADVERT_NAME, SET_ADVERT_LATLON, radio settings, the key | `01 01` | Settings owns the name, the position and the radio; the key never leaves by Bluetooth (Q306, Q323, Q324). |
| REMOVE_CONTACT, SEND_CHANNEL_TXT_MSG shorter than their fields: read past the frame | `01 06` (illegal argument) | Quirk 2: refused rather than read from stale bytes. |
| SEND_TXT_MSG: `txt_type` 0, 1 or 3; the app retries with `attempt` 1, 2… | Plain text only (`01 01` otherwise); a retry (same contact prefix, same timestamp) gets the first SENT again and nothing is sent | Remote commands are M7. Our node makes its own 3 attempts (M5, Q311), and SEND_CONFIRMED carries the attempt-0 ACK code the first SENT gave. |
| SENT's timeout: one attempt's | The device's, for all its attempts | So the app doesn't retry while the node still is. |
| SET_DEVICE_TIME: never backwards | The device decides | The phone's time is a clock among GNSS and Wi-Fi time (Q325). |
| Message frames made when a message arrives, in the app version of that moment | Made when the app syncs it, in the version it last gave | Quirk 8: a message received before the first DEVICE_QUERY still reaches a V3 app as V3. |
| Offline queue full: the oldest channel message goes, or the new one if all are private | The oldest goes, whatever it is | Q327. |
| GET_CHANNEL's name: stale bytes after the NUL | Zero-padded | Quirk 6. |
| Channel slots: 8 fixed slots; SET_CHANNEL writes one, an emptied slot stays empty | The same 8 slots, each bound by name to a channel of the device's list (`SlotMap`): a channel keeps its slot while it stays, one leaving (from the app, the Mesh App or the console) empties its slot only, a channel added on the device takes the first empty slot. SET_CHANNEL with a name puts that channel in the slot; slot 0 is Public's, and SET_CHANNEL to it with another channel is `01 06`. Bindings last while Bluetooth runs, so a queued message keeps its slot | The device keeps its list without gaps; slot i used to be its i-th channel, and a channel leaving moved the later ones down a slot under the app: a post to the slot it showed went out on the next channel (re-check of 2026-11-19, item 10). |
| GET_CONTACT_BY_KEY (`MyMesh.cpp:1371-1378`, `1E <key 32>` → the contact record or ERR 02): no length check, a short frame reads stale bytes | ERR 02 under 33 bytes | Quirk 2. Asked by app v1.51.1 for a contact it shows (M6 step 4). |
| GET_ADVERT_PATH (`MyMesh.cpp:1893-1912`, `2A <reserved> <key 32>`, matched on 7 bytes → `16 <heard utc 4> <path_len> <path>`): a table of the last 16 adverts heard, by upstream's clock | Every node in the list whose advert was heard since the start, with our clock's time (0 while unknown); none from the card | The node list is the contacts (Q326); a path isn't kept on the card. |
| SEND_LOGIN (`MyMesh.cpp:1577-1597`): any contact, a repeater's admin login too; the password as sent | Rooms only: `01 02` for a node not in the list, `01 04` for another kind of node or while Mesh is Listening; the password the room says yes to is kept on the device (Q341) | Rooms as a client are M6's step 5 (Q339); a repeater's administration is M7. |
| LOGIN_SUCCESS: the newer form, with the server's time, ACL permissions and firmware level | The older form: `85 <permissions> <key 6>` | The app reads both; the device doesn't keep the rest. |
| HAS_CONNECTION, LOGOUT: upstream's keep-alive connections | Whether the room let us in since the mesh started; logging out forgets that here only | Upstream's companion no longer sends keep-alives; the room keeps its own list. |
| A contacts list survives a disconnect | It ends with the connection | The next connection asks again. |
| PUSH_CODE_LOG_RX_DATA for every packet heard | Not sent | Outside Q324. |
