# libssh ships its own copy of curve25519 (src/external/curve25519_ref.c), whose two functions,
# crypto_scalarmult and crypto_scalarmult_base, have the names libsodium's have: and libsodium is
# already in the firmware, for WireGuard. Two definitions don't link. libssh's copy is left out
# of the build and it uses libsodium's, which is the same function (issue #2, docs/milestones/N1.md).
#
# A `pre:` script: the libraries are built by the platform's own script, which runs before any `post:` one.
Import("env")  # noqa: F821  (provided by PlatformIO)

env.AddBuildMiddleware(lambda env, node: None, "*LibSSH-ESP32*curve25519_ref.c")  # noqa: F821
