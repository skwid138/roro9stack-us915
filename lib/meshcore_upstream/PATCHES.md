# Changes to upstream's files

Every file in `src/` is as upstream has it at the pinned commit (README.md), but for three fixes from upstream's `dev` branch, taken ahead of its next release (below). What else differs is what they are built with (`port/`):

- **Ed25519 verification is libsodium's**, which refuses non-canonical signatures and small-order public keys. rweather's accepts some of them. No honest node sends one.
- **The key exchange refuses what libsodium can't convert** (a public key not on the curve, or of small order): the shared secret is then all zeros, which upstream's own checks already treat as unusable. orlp computed something anyway.

Add an entry here, with the reason, for any change made to a file in `src/`.

## Taken from upstream's dev branch (2026-11-24)

Each applied as upstream wrote it, to the files we have of it; the next bump that includes them drops them from this list.

- **`060fd219`** (2026-10-20), `BaseChatMesh.cpp`, `ContactInfo.h`: a contact slot whose key is all zeros is skipped when contacts are looked up (`ContactInfo::isEmptySlot()`). Its key would match the hash 0x00 and give an all-zero shared secret with any key. Here an advert with that key fails libsodium's verification first, so it was not reachable from the air; the fix keeps it that way for every caller. Upstream's test (gtest, with stubbed identities) is not ported.
- **`56b5f4e9`** (2026-10-22), `BaseChatMesh.cpp`: `sendGroupMessage()` refuses a negative text length, which `memcpy()` would read as about 4 GB. Upstream reached it from a short companion frame; our companion checks the frame's length first (`lib/companion`, `kSendChannelTxtMsg`), and our channel messages don't go through `sendGroupMessage()`.
- **`22465869`** (2026-11-11), `BaseChatMesh.cpp`: the remote CLI reply buffer in `onPeerDataRecv()` is 169 bytes, not 166: a reply with its 3-byte prefix wrote 2 bytes past it.

