#include <sys/types.h>
#include <unistd.h>
#include <pwd.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <netdb.h>
#include <lwip/sockets.h>

// Dummy implementation of libssh required functions

uid_t getuid(void)
{
    return 0;  // Return fake UID
}

// roro9stack: one user, whose home has no files (libssh makes ~/.ssh and the known hosts' paths from it, and
// stopped at "Couldn't apply options" without it). As LibSSH-ESP32 answered; nothing here reads them.
static struct passwd roro_user = {
    .pw_name = "root", .pw_passwd = "", .pw_uid = 0, .pw_gid = 0, .pw_gecos = "", .pw_dir = "/nohome", .pw_shell = "",
};

int getpwuid_r(uid_t uid, struct passwd *pwd, char *buf, size_t buflen, struct passwd **result)
{
    (void)uid, (void)buf, (void)buflen;
    *pwd = roro_user;
    if (result) {
        *result = pwd;
    }
    return 0;
}

struct passwd *getpwnam(const char *name)
{
    (void)name;
    return &roro_user;
}

pid_t waitpid(pid_t pid, int *wstatus, int options)
{
    return -1;  // Simulate failure
}

// roro9stack: lwIP has no gai_strerror (Espressif's port takes it from espressif/sock_utils); weak, so that a
// framework with one wins.
__attribute__((weak)) const char *gai_strerror(int errcode)
{
    (void)errcode;
    return "name lookup failed";
}

// roro9stack: only ProxyJump (ssh_socket_connect_proxyjump) wants it, which nothing here uses.
__attribute__((weak)) int socketpair(int domain, int type, int protocol, int sv[2])
{
    (void)domain, (void)type, (void)protocol, (void)sv;
    errno = ENOSYS;
    return -1;
}

// roro9stack: ESP-IDF 5.5 declares getnameinfo (lwip/port/include/netdb.h) but has none. libssh asks only for
// numbers (NI_NUMERICHOST | NI_NUMERICSERV), to log the address it connects to: written here from the address.
__attribute__((weak)) int getnameinfo(const struct sockaddr *addr, socklen_t addrlen, char *host, socklen_t hostlen,
                                      char *serv, socklen_t servlen, int flags)
{
    (void)flags;
    unsigned port;
    const void *ip;
    if (addr->sa_family == AF_INET && addrlen >= sizeof(struct sockaddr_in)) {
        const struct sockaddr_in *in = (const struct sockaddr_in *)addr;
        ip = &in->sin_addr, port = ntohs(in->sin_port);
#if CONFIG_LWIP_IPV6
    } else if (addr->sa_family == AF_INET6 && addrlen >= sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)addr;
        ip = &in6->sin6_addr, port = ntohs(in6->sin6_port);
#endif
    } else {
        return EAI_FAMILY;
    }
    if (host && hostlen && !inet_ntop(addr->sa_family, ip, host, hostlen)) return EAI_FAIL;
    if (serv && servlen && snprintf(serv, servlen, "%u", port) >= (int)servlen) return EAI_FAIL;
    return 0;
}

// roro9stack: for %l in an SSH configuration, which nothing here has (LibSSH-ESP32's answer).
__attribute__((weak)) int gethostname(char *name, size_t len)
{
    if (len == 0) return -1;
    strncpy(name, "roro9stack", len);
    name[len - 1] = '\0';
    return 0;
}
