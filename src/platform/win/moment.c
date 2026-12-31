// The app in front and the title of its window. The number that stands for it is the window itself.
#include "vein_win.h"
#include <stdio.h>
#include <string.h>

// One line, whatever is in it. The end of the text is where it no longer fits.
static void add_field(char *out, size_t room, const WCHAR *wide) {
    char text[4096];
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, sizeof(text), NULL, NULL)) return;
    size_t at = strlen(out);
    for (const char *p = text; *p && at + 3 < room; p++) {
        char c = *p, mark = c == '\\' ? '\\' : c == '\t' ? 't' : c == '\n' || c == '\r' ? 'n' : 0;
        if (mark) { out[at++] = '\\'; out[at++] = mark; } else out[at++] = c;
    }
    out[at] = 0;
}

uint64_t vein_moment(uint64_t ref, uint32_t parts, uint8_t *out, uint64_t cap) {
    HWND window = ref == 0 ? GetForegroundWindow() : (HWND)(uintptr_t)ref;
    DWORD pid = 0;
    if (ref == 0 && window) {
        // Nothing while Vein itself is in front. Otherwise the window that is meant everywhere.
        GetWindowThreadProcessId(window, &pid);
        if (pid == GetCurrentProcessId()) return 0;
        window = vein_target();
    }
    if (!window || !IsWindow(window)) return 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return 0;
    char line[24000] = "";
    if (parts & 1) {
        WCHAR path[1024], name[1024];
        if (!vein_owner(window, path, 1024)) return 0;
        const WCHAR *base = vein_leaf(path);
        wcscpy(name, base);
        WCHAR *end = wcsrchr(name, L'.');
        if (end) *end = 0;
        strcpy(line, "app\t");
        const WCHAR *fields[4] = { name, base, path, path };
        for (int i = 0; i < 4; i++) { add_field(line, 18000, fields[i]); strcat(line, "\t"); }
        char number[32];
        snprintf(number, sizeof(number), "%llu", (unsigned long long)(uintptr_t)window);
        strcat(line, number);
    }
    if (parts & 2) {
        WCHAR title[512] = L"";
        GetWindowTextW(window, title, 512);
        if (line[0]) strcat(line, "\n");
        strcat(line, "title\t");
        add_field(line, sizeof(line), title);
    }
    uint64_t need = strlen(line);
    if (out && cap >= need) memcpy(out, line, (size_t)need);
    return need;
}

int32_t vein_moment_tab(uint64_t ref, uint32_t at, const uint8_t *title, uint64_t len) { (void)ref; (void)at; (void)title; (void)len; return -2; }
