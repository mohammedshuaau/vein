// Windows supplies the aggregate level. Unknown capacity and absent batteries are unavailable.
#include "vein_win.h"
#include <powrprof.h>
#include <powersetting.h>

static HPOWERNOTIFY registration;
static const GUID remaining = {0xa7ad8041, 0xb45a, 0x4cae, {0x87, 0xa3, 0xee, 0xcb, 0xb4, 0x68, 0xa9, 0xe1}};

int32_t vein_battery_level(void) {
    SYSTEM_POWER_STATUS status;
    if (!GetSystemPowerStatus(&status) || (status.BatteryFlag & 128) || status.BatteryLifePercent > 100) return -1;
    return status.BatteryLifePercent;
}

static ULONG CALLBACK power_changed(PVOID context, ULONG type, PVOID setting) {
    (void)setting;
    if (type == PBT_POWERSETTINGCHANGE) vein_post(0x20000000u | (uint32_t)(uintptr_t)context);
    return ERROR_SUCCESS;
}

int32_t vein_watch_battery(uint32_t identifier) {
    if (registration) {
        if (PowerSettingUnregisterNotification(registration) != ERROR_SUCCESS) return 0;
        registration = NULL;
    }
    if (!identifier) return 1;
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS params = {power_changed, (PVOID)(uintptr_t)identifier};
    HPOWERNOTIFY next = NULL;
    if (PowerSettingRegisterNotification(&remaining, DEVICE_NOTIFY_CALLBACK, &params, &next) != ERROR_SUCCESS) return 0;
    registration = next;
    return 1;
}
