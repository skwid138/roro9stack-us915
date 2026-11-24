# Upstream MeshCore's protocol core

The files in `src/` are copied from **[meshcore-dev/MeshCore](https://github.com/meshcore-dev/MeshCore)**, MIT-licensed (`LICENSE`). Why we vendor them instead of writing our own: ADR 0011 and docs/milestones/M4.md, Q293–Q295.

**Pinned at:** `81dbae592ffad40b4212bc0b37e82b38da08f4bc` (2026-10-15), library version 1.10.0. Three fixes from upstream's `dev` branch are applied on top (`PATCHES.md`).

| Here | Upstream |
|---|---|
| `src/Dispatcher.*`, `Identity.*`, `Mesh.*`, `MeshCore.h`, `Packet.*`, `Utils.*` | `src/` |
| `src/helpers/BaseChatMesh.*`, `TxtDataHelpers.*`, `AdvertDataHelpers.*`, `ContactInfo.h`, `ChannelDetails.h`, `UTF8Helpers.h`, `SimpleMeshTables.h`, `StaticPoolPacketManager.*` | `src/helpers/` |

**Built with** `MAX_CONTACTS=24`, `MAX_GROUP_CHANNELS=8` and `MAX_CONNECTIONS=1` (defined once in lib/mesh/src/mesh_tables.h, which both builds give every file: they change the classes' layout, so every file must agree; M4, Q297, Q298, Q313).

Nothing else of upstream's is used: not its boards, radios, examples or companion protocol.

## port/

Upstream builds against three libraries we don't take. `port/` gives the same names and calls, on what the firmware already has:

| Header | Stands in for | Built on |
|---|---|---|
| `SHA256.h` | rweather/Crypto `SHA256` (hash, HMAC) | `roro::Sha256` (lib/ota) |
| `AES.h` | rweather/Crypto `AES128` | `roro::meshcore::Aes128` (lib/meshcore) |
| `Ed25519.h` | rweather/Crypto `Ed25519::verify` | libsodium |
| `ed_25519.h` | orlp/ed25519: keys, signing, key exchange | libsodium |
| `base64.hpp` | densaugeo/base64 `decode_base64` | — |

Private keys keep orlp's 64-byte form (the SHA-512 of the seed, clamped), so a key moves between this device and an upstream node unchanged. The host tests (`test/test_meshcore_upstream`) hold the port to upstream's results.

## Updating

By hand, one pull request per bump (M4, Q294):

1. Copy the files in the table above from the new commit; nothing else.
2. Update the commit and version here and in `library.json`, and summarise upstream's changes in the pull request.
3. Check `PATCHES.md` still applies, and that `port/` still covers what `src/` includes.
4. Run the host tests.
