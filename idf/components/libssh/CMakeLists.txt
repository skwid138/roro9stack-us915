# libssh 0.12.2 (third_party/libssh, fetch_sources.sh), a client on mbedTLS: upstream's sources for its
# mbedTLS build (its src/CMakeLists.txt, WITH_MBEDTLS), with patches/libssh applied:
# - 0001: libssh on mbedTLS 4 too (ESP-IDF 6), from libssh's master, as Espressif's port carries it;
# - 0002: Espressif's ESP-IDF build fixes (github.com/david-cermak/libssh), whose port/ files are ours here;
# - 0003-0005: ours: a channel read without its buffer returns an error; the packet size and window settable (below);
#   #warn spelt #warning (mbedTLS without threading, ESP-IDF 5.5); 0006: its constant tables in flash, as
#   LibSSH-ESP32 had them (the cipher table alone is 7 KB).
# SFTP's client is in (sftp.c, sftp_common.c, WITH_SFTP in config.h): the Shell's scp goes over it.
# Left out:
# - the server (bind, server, sftpserver), as config.h leaves out WITH_SERVER;
# - scp.c, its SCP, which 0.12 deprecates for SFTP; sftp_aio.c, its SFTP with requests in flight, which nothing uses;
# - the post-quantum key exchanges (sntrup761, ML-KEM: 80 KB of code and 40 KB of stack, Espressif's note);
# - its own Curve25519 and Ed25519 (external/curve25519_ref, ed25519, fe25519, ge25519, sc25519): libsodium's
#   have the same names, and are already here for MeshCore and WireGuard; libssh uses them. Its private key is
#   the seed and the public key, as libsodium's, so the device's key is the same (docs/milestones/M4.md);
# - legacy.c, its deprecated API; getpass.c, ssh_getpass(), which nothing calls (the SSH App asks for passwords
#   itself) and which needs termios, off in ESP-IDF 6;
# - threads/pthread.c: libssh's locks are its no-op ones (config.h), as with LibSSH-ESP32: each session is
#   used by one task.
# ChaCha20-Poly1305 is libssh's own (external/chacha, poly1305): mbedTLS 4 has no Poly1305.
set(dir ${CMAKE_CURRENT_LIST_DIR}/../../third_party/libssh)
set(srcs
    agent.c auth.c base64.c bignum.c buffer.c callbacks.c channels.c client.c config.c connect.c connector.c
    crypto_common.c curve25519.c dh.c ecdh.c error.c gzip.c init.c kdf.c kex.c known_hosts.c
    knownhosts.c log.c match.c messages.c misc.c options.c packet.c packet_cb.c packet_crypt.c pcap.c pki.c
    pki_context.c pki_container_openssh.c poll.c session.c sftp.c sftp_common.c socket.c string.c threads.c ttyopts.c
    wrapper.c external/bcrypt_pbkdf.c external/blowfish.c config_parser.c token.c pki_ed25519_common.c
    threads/noop.c
    threads/mbedtls.c libmbedcrypto.c mbedcrypto_missing.c mbedcrypto_v4.c pki_mbedcrypto.c ecdh_mbedcrypto.c
    getrandom_mbedcrypto.c md_mbedcrypto.c dh_key.c pki_ed25519.c
    external/chacha.c external/poly1305.c chachapoly.c
    curve25519_fallback.c)
list(TRANSFORM srcs PREPEND ${dir}/src/)
idf_component_register(SRCS ${srcs} port/idf_stubs.c
                       INCLUDE_DIRS ${dir}/include port
                       PRIV_INCLUDE_DIRS ${dir}/src
                       REQUIRES lwip mbedtls espressif__libsodium vfs)
target_compile_definitions(${COMPONENT_LIB} PUBLIC LIBSSH_STATIC)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format -Wno-int-conversion -Wno-char-subscripts)
# A channel's packets 4 KB at most (32 KB as it comes), its window kept at 8 KB (64 packets as it comes), as
# LibSSH-ESP32 had them: a data packet sits at once in the socket's buffer, decrypted, and in the channel's. In
# 32 KB packets an SCP download took the heap to 17 KB, its largest block to 6 KB, until a packet found no room and
# the channel lost its buffer (2026-11-23, patches/libssh 0003); with a 256 KB window a 200 KB download took it to
# 13 KB, its largest block to 7 KB (2026-11-24).
target_compile_definitions(${COMPONENT_LIB} PRIVATE CHANNEL_MAX_PACKET=4096 WINDOW_DEFAULT=8000)
