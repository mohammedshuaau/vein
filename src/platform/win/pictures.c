// The own picture of an app or a file, as Explorer shows it.
#define COBJMACROS
#include "vein_win.h"
#include <initguid.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LARGEST = 256, PATH_MOST = 4096 };

// Asking for a file on another computer can take half a minute, and tells that computer who the user is.
static int is_far(const WCHAR *path) {
    if (wcsstr(path, L"://")) return 1;
    if (wcsncmp(path, L"\\\\?\\", 4) == 0) {
        path += 4;
        if (_wcsnicmp(path, L"UNC\\", 4) == 0) return 1;
    }
    if ((path[0] == L'\\' || path[0] == L'/') && (path[1] == L'\\' || path[1] == L'/')) return 1;
    WCHAR root[4] = { path[0], L':', L'\\', 0 };
    return path[0] && path[1] == L':' && GetDriveTypeW(root) == DRIVE_REMOTE;
}

// The same for a path from a file, which can begin with an @ and hold names such as %SystemRoot%.
static int leads_far(const WCHAR *said) {
    WCHAR full[PATH_MOST];
    while (*said == L'@' || *said == L'"' || *said == L' ') said++;
    DWORD n = ExpandEnvironmentStringsW(said, full, PATH_MOST);
    return n == 0 || n > PATH_MOST || is_far(full);
}

static int line_leads_far(const WCHAR *file, const WCHAR *part, const WCHAR *key) {
    WCHAR said[1024];
    return GetPrivateProfileStringW(part, key, L"", said, ARRAYSIZE(said), file) > 0 && leads_far(said);
}

// The file and the picture that a shortcut names, read without looking for either.
static int shortcut_leads_far(const WCHAR *path) {
    IShellLinkW *link = NULL;
    IPersistFile *file = NULL;
    WCHAR said[PATH_MOST];
    int far_away = 1, which = 0;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link))) return 1;
    if (SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file)) && SUCCEEDED(IPersistFile_Load(file, path, STGM_READ | STGM_SHARE_DENY_NONE))) {
        said[0] = 0;
        far_away = SUCCEEDED(IShellLinkW_GetIconLocation(link, said, PATH_MOST, &which)) && said[0] && leads_far(said);
        said[0] = 0;
        // An app of the Store or an installer has no path here, and is on this computer.
        if (!far_away && SUCCEEDED(IShellLinkW_GetPath(link, said, PATH_MOST, NULL, SLGP_RAWPATH)) && said[0]) far_away = leads_far(said);
    }
    if (file) IPersistFile_Release(file);
    IShellLinkW_Release(link);
    return far_away;
}

// Some files say themselves where their picture is, and that can be a computer of a stranger.
static int may_ask(const WCHAR *path) {
    if (is_far(path)) return 0;
    DWORD kind = GetFileAttributesW(path);
    if (kind == INVALID_FILE_ATTRIBUTES) return 0;
    if (kind & FILE_ATTRIBUTE_DIRECTORY) {
        WCHAR own[PATH_MOST];
        if (!(kind & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM)) || _snwprintf(own, PATH_MOST, L"%ls\\desktop.ini", path) <= 0) return 1;
        own[PATH_MOST - 1] = 0;
        return !line_leads_far(own, L".ShellClassInfo", L"IconResource") && !line_leads_far(own, L".ShellClassInfo", L"IconFile");
    }
    const WCHAR *end = PathFindExtensionW(path);
    if (_wcsicmp(end, L".lnk") == 0) return !shortcut_leads_far(path);
    if (_wcsicmp(end, L".url") == 0) return !line_leads_far(path, L"InternetShortcut", L"IconFile");
    return _wcsicmp(end, L".scf") && _wcsicmp(end, L".library-ms") && _wcsicmp(end, L".searchconnector-ms") && _wcsicmp(end, L".pif");
}

// Windows gives colours that are already multiplied by how solid a dot is. A picture without that knowledge has 0 everywhere and is solid.
void vein_straighten(uint8_t *dots, size_t count) {
    int knows = 0;
    for (size_t i = 0; i < count && !knows; i++) knows = dots[i * 4 + 3] != 0;
    for (size_t i = 0; i < count; i++) {
        uint8_t *p = dots + i * 4, blue = p[0];
        unsigned solid = knows ? p[3] : 255;
        p[0] = p[2]; p[2] = blue; p[3] = (uint8_t)solid;
        if (solid == 255) continue;
        for (int c = 0; c < 3; c++) {
            unsigned straight = solid ? (p[c] * 255u + solid / 2) / solid : 0;
            p[c] = (uint8_t)(straight > 255 ? 255 : straight);
        }
    }
}

static uint64_t copy_dots(HBITMAP picture, uint32_t side, uint8_t *out, size_t room) {
    BITMAP is;
    if (!GetObjectW(picture, sizeof is, &is) || is.bmWidth <= 0 || is.bmHeight <= 0 || (uint32_t)is.bmWidth > side || (uint32_t)is.bmHeight > side) return 0;
    size_t count = (size_t)is.bmWidth * (size_t)is.bmHeight;
    if (room < count * 4) return 0;
    // A height below zero asks for the top row first, whichever way the picture is kept.
    BITMAPINFO form = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = is.bmWidth, .biHeight = -is.bmHeight, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB } };
    HDC screen = GetDC(NULL);
    int rows = screen ? GetDIBits(screen, picture, 0, (UINT)is.bmHeight, out, &form, DIB_RGB_COLORS) : 0;
    if (screen) ReleaseDC(NULL, screen);
    if (rows != is.bmHeight) return 0;
    vein_straighten(out, count);
    return (uint64_t)is.bmWidth << 32 | (uint32_t)is.bmHeight;
}

static uint64_t file_picture(const uint8_t *target, size_t n, uint32_t side, uint8_t *out, size_t room) {
    WCHAR *path = vein_utf8_to_wide(target, n);
    uint64_t got = 0;
    if (!path) return 0;
    for (WCHAR *p = path; *p; p++) if (*p == L'/') *p = L'\\';
    int store = _wcsnicmp(path, L"shell:AppsFolder\\", 17) == 0;
    IShellItemImageFactory *maker = NULL;
    if ((store || may_ask(path)) && SUCCEEDED(SHCreateItemFromParsingName(path, NULL, &IID_IShellItemImageFactory, (void **)&maker))) {
        HBITMAP picture = NULL;
        SIZE size = { (LONG)side, (LONG)side };
        if (SUCCEEDED(IShellItemImageFactory_GetImage(maker, size, SIIGBF_ICONONLY, &picture)) && picture) {
            got = copy_dots(picture, side, out, room);
            DeleteObject(picture);
        }
        IShellItemImageFactory_Release(maker);
    }
    free(path);
    return got;
}

uint64_t vein_app_picture(const uint8_t *target, size_t n, uint32_t side, uint8_t *out, size_t room) {
    if (!target || !out || n == 0 || n >= PATH_MOST || side == 0) return 0;
    if (side > LARGEST) side = LARGEST;
    HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    int emoji = n > 6 && memcmp(target, "emoji:", 6) == 0;
    uint64_t got = emoji ? vein_emoji_picture(target + 6, n - 6, side, out, room) : file_picture(target, n, side, out, room);
    if (SUCCEEDED(ready)) CoUninitialize();
    return got;
}
