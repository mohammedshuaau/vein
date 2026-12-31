// Dragging files or a text out of Vein's window into another program.
#define COBJMACROS
#include "vein_win.h"
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>

enum { FILES_MOST = 500, DATA_MOST = 16 << 20 };

static int button_is_down(void) {
    // Of a mouse for the left hand the other button is the first one.
    return (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
}

// Windows itself makes what Explorer would give, in every form that programs ask for.
static IDataObject *some_files(const uint8_t *data, size_t n) {
    PIDLIST_ABSOLUTE *all = calloc(FILES_MOST, sizeof *all);
    IDataObject *made = NULL;
    IShellItemArray *items = NULL;
    UINT count = 0;
    for (size_t at = 0; all && at < n && count < FILES_MOST;) {
        const uint8_t *end = memchr(data + at, '\n', n - at);
        size_t len = end ? (size_t)(end - data) - at : n - at;
        WCHAR *path = vein_utf8_to_wide(data + at, len);
        at += len + 1;
        for (WCHAR *p = path; p && *p; p++) if (*p == L'/') *p = L'\\';
        // One that is gone by now is left out.
        if (path && SUCCEEDED(SHParseDisplayName(path, NULL, &all[count], 0, NULL))) count++;
        free(path);
    }
    if (count && SUCCEEDED(SHCreateShellItemArrayFromIDLists(count, (PCIDLIST_ABSOLUTE_ARRAY)all, &items))) {
        if (FAILED(IShellItemArray_BindToHandler(items, NULL, &BHID_DataObject, &IID_IDataObject, (void **)&made))) made = NULL;
        IShellItemArray_Release(items);
    }
    for (UINT i = 0; i < count; i++) ILFree(all[i]);
    free(all);
    return made;
}

static IDataObject *some_text(const uint8_t *data, size_t n) {
    WCHAR *words = vein_utf8_to_wide(data, n);
    IDataObject *made = NULL;
    if (!words) return NULL;
    size_t size = (wcslen(words) + 1) * sizeof(WCHAR);
    FORMATETC form = { CF_UNICODETEXT, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM held = { .tymed = TYMED_HGLOBAL, .hGlobal = GlobalAlloc(GMEM_MOVEABLE, size) };
    void *to = held.hGlobal ? GlobalLock(held.hGlobal) : NULL;
    if (to) { memcpy(to, words, size); GlobalUnlock(held.hGlobal); }
    free(words);
    // One of the system without anything in it, which takes what it is given.
    if (to && SUCCEEDED(SHCreateDataObject(NULL, 0, NULL, NULL, &IID_IDataObject, (void **)&made))) {
        if (SUCCEEDED(IDataObject_SetData(made, &form, &held, TRUE))) return made;
        IDataObject_Release(made);
    }
    if (held.hGlobal) GlobalFree(held.hGlobal);
    return NULL;
}

IDataObject *vein_drag_data(uint32_t kind, const uint8_t *data, size_t n) {
    if (!data || n == 0 || n > DATA_MOST) return NULL;
    return kind == 1 ? some_files(data, n) : kind == 2 ? some_text(data, n) : NULL;
}

int32_t vein_drag_out(uint32_t kind, const uint8_t *data, size_t n) {
    // The window that has the pointer since the button went down.
    HWND from = GetCapture();
    if (!button_is_down() || FAILED(OleInitialize(NULL))) return 0;
    IDataObject *given = vein_drag_data(kind, data, n);
    HRESULT how = E_FAIL;
    // Without a source of our own, Windows takes its own: Escape ends it, and letting the button go drops.
    if (given) {
        DWORD done = DROPEFFECT_NONE;
        if (!from) from = vein_panel_hwnd();
        ReleaseCapture();
        how = SHDoDragDrop(NULL, given, NULL, DROPEFFECT_COPY, &done);
        IDataObject_Release(given);
        // The drag took the message that the button went up, and Blood would wait for it. Far outside, so that it is no click on what lies there.
        if (from) PostMessageW(from, WM_LBUTTONUP, 0, MAKELPARAM(-9999, -9999));
    }
    OleUninitialize();
    return SUCCEEDED(how) ? 1 : 0;
}
