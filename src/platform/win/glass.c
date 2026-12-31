// Windows 11 Desktop Acrylic backdrop (`DWMWA_SYSTEMBACKDROP_TYPE`, build 22621+).
#include "vein_win.h"
#include <dwmapi.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
#ifndef DWMSBT_NONE
#define DWMSBT_NONE 1
#endif
#ifndef DWMSBT_TRANSIENTWINDOW
#define DWMSBT_TRANSIENTWINDOW 3
#endif

#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
enum { CORNERS_SHARP = 1, CORNERS_ROUND = 2 };
#define BORDER_USUAL 0xFFFFFFFFu
#define BORDER_NONE 0xFFFFFFFEu

// The glass covers the whole window here. Only Blood sets the size of the window (`State.frame_h`): a size that is set behind its back comes back to it
// as news, after the next skin already has another one, and then the page is laid out for a window that is gone.
uint32_t vein_glass(uint32_t kind, uint32_t dark, float height, float radius, uint32_t animate) {
    (void)height; (void)animate;
    HWND hw = vein_panel_hwnd();
    if (!hw) return 0;
    BOOL use_dark = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hw, DWMWA_USE_IMMERSIVE_DARK_MODE, &use_dark, sizeof(use_dark));
    DWORD backdrop = kind == 0 ? DWMSBT_NONE : DWMSBT_TRANSIENTWINDOW;
    int on = SUCCEEDED(DwmSetWindowAttribute(hw, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop))) && kind != 0;
    // Without glass the panel draws its own edge, and the window around it must not show one.
    DWORD corner = on && radius > 1.0f ? CORNERS_ROUND : CORNERS_SHARP;
    DwmSetWindowAttribute(hw, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    COLORREF border = on ? BORDER_USUAL : BORDER_NONE;
    DwmSetWindowAttribute(hw, DWMWA_BORDER_COLOR, &border, sizeof(border));
    return on ? 1 : 0;
}
