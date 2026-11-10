# Changes to upstream's files

None: every file in `src/` is as upstream has it at the pinned commit (README.md). What differs is what they are built with (`port/`), and that is all:

- **Ed25519 verification is libsodium's**, which refuses non-canonical signatures and small-order public keys. rweather's accepts some of them. No honest node sends one.
- **The key exchange refuses what libsodium can't convert** (a public key not on the curve, or of small order): the shared secret is then all zeros, which upstream's own checks already treat as unusable. orlp computed something anyway.

Add an entry here, with the reason, for any change made to a file in `src/`.
