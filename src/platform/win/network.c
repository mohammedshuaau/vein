// Events for address additions, removals and changes on either IP family. No initial callback.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "vein_win.h"
#include <iphlpapi.h>
#include <netioapi.h>

static HANDLE registration;

static VOID CALLBACK address_changed(PVOID context, PMIB_UNICASTIPADDRESS_ROW row, MIB_NOTIFICATION_TYPE type) {
    (void)row;
    if (type != MibInitialNotification) vein_post(0x20000000u | (uint32_t)(uintptr_t)context);
}

int32_t vein_watch_network(uint32_t identifier) {
    if (registration) {
        if (CancelMibChangeNotify2(registration) != NO_ERROR) return 0;
        registration = NULL;
    }
    if (!identifier) return 1;
    HANDLE next = NULL;
    if (NotifyUnicastIpAddressChange(AF_UNSPEC, address_changed, (PVOID)(uintptr_t)identifier, FALSE, &next) != NO_ERROR) return 0;
    registration = next;
    return 1;
}
