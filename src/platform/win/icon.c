// Vein's own icon: beside the clock, in the taskbar and in Alt+Tab. It is part of the program, because a program that Blood builds has no resources.
#include "vein_win.h"
#include "icon_data.h"

HICON vein_own_icon(int side) {
    int last = (int)ARRAYSIZE(icon_sizes) - 1, pick = 0;
    while (pick < last && icon_sizes[pick].side < side) pick++;
    // Windows only reads it, but asks for memory that may be written.
    return CreateIconFromResourceEx((BYTE *)(uintptr_t)(icon_bytes + icon_sizes[pick].at), icon_sizes[pick].size, TRUE, 0x00030000, side, side, LR_DEFAULTCOLOR);
}

int vein_tray_side(void) {
    HWND bar = FindWindowW(L"Shell_TrayWnd", NULL);
    UINT dpi = bar ? GetDpiForWindow(bar) : 0;
    return GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : GetDpiForSystem());
}

// For the whole class: windows that open later have it from the start.
void vein_wear_icon(void) {
    static HICON large, small;
    HWND any = vein_panel_hwnd();
    if (large || !any) return;
    UINT dpi = GetDpiForSystem();
    large = vein_own_icon(GetSystemMetricsForDpi(SM_CXICON, dpi));
    small = vein_own_icon(GetSystemMetricsForDpi(SM_CXSMICON, dpi));
    if (large) SetClassLongPtrW(any, GCLP_HICON, (LONG_PTR)large);
    if (small) SetClassLongPtrW(any, GCLP_HICONSM, (LONG_PTR)small);
}
