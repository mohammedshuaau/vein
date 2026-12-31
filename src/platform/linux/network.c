// The kernel's local route socket reports IPv4 and IPv6 address changes without network traffic.
#include "listener.h"
#include <linux/rtnetlink.h>
#include <sys/socket.h>

static VeinListener addresses;

int32_t vein_watch_network(uint32_t identifier) {
    end_listener(&addresses);
    if (!identifier) return 1;
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (fd < 0) return 0;
    struct sockaddr_nl local = {.nl_family = AF_NETLINK, .nl_groups = RTMGRP_IPV4_IFADDR | RTMGRP_IPV6_IFADDR};
    if (bind(fd, (struct sockaddr *)&local, sizeof local) != 0) { close(fd); return 0; }
    return start_listener(&addresses, fd, 0x20000000u | identifier, NULL);
}
