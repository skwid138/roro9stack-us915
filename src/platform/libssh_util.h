#pragma once

#include <string>

#include <libssh/libssh.h>

// What the SSH Service and the Scp Service both do with libssh.
namespace roro::sshutil {

// libssh_begin(), once.
void startLibrary();
// "SHA256:..." of the key the server showed, or "".
std::string fingerprintOf(ssh_session s);

}  // namespace roro::sshutil
