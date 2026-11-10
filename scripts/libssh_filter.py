# libssh ships its own copies of curve25519 and Ed25519 (src/external/), whose functions have the
# names libsodium's have: and libsodium is already in the firmware, for WireGuard and MeshCore. Two
# definitions don't link. libssh's copies are left out of the build and it uses libsodium's, which
# are the same functions with the same key formats (a 64-byte Ed25519 private key is the seed, then
# the public key, in both).
#
# - curve25519_ref.c: since the SSH client (issue #2, docs/milestones/N1.md).
# - ed25519.c and the field, group and scalar code only it uses (fe25519.c, ge25519.c, sc25519.c):
#   since MeshCore verifies adverts with libsodium (docs/milestones/M4.md, step 1). libsodium's
#   verification object also defines crypto_sign_ed25519_open, so the two can't both be linked.
#
# A `pre:` script: the libraries are built by the platform's own script, which runs before any `post:` one.
Import("env")  # noqa: F821  (provided by PlatformIO)

for name in ("curve25519_ref.c", "ed25519.c", "fe25519.c", "ge25519.c", "sc25519.c"):
    env.AddBuildMiddleware(lambda env, node: None, "*LibSSH-ESP32*external*" + name)  # noqa: F821
