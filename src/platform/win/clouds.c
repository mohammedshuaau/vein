// Which folders belong to a cloud, which of their folders are really on this computer, and which of the user's own folders a cloud
// has moved into its folder. The file index asks.
#include "vein_win.h"
#include <knownfolders.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *out; size_t room, used; } Said;

static void add_line(Said *said, const char *kind, const WCHAR *path) {
    char text[4 * MAX_PATH + 4];
    if (!path || !*path || wcschr(path, L'\n') || !vein_to_utf8(path, text, sizeof text)) return;
    size_t head = strlen(kind), body = strlen(text), all = head + 1 + body + 1;
    if (said->used + all <= said->room) {
        uint8_t *at = said->out + said->used;
        memcpy(at, kind, head);
        at[head] = '\t';
        memcpy(at + head + 1, text, body);
        at[all - 1] = '\n';
    }
    said->used += all;
}

// Every cloud that shows its files through Windows is written down there with its folder: OneDrive, iCloud, Dropbox and others.
static void add_registered(Said *said) {
    const WCHAR *top = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\SyncRootManager";
    HKEY all;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, top, 0, KEY_READ | KEY_WOW64_64KEY, &all) != ERROR_SUCCESS) return;
    WCHAR name[256];
    DWORD letters = 256;
    for (DWORD i = 0; RegEnumKeyExW(all, i, name, &letters, NULL, NULL, NULL, NULL) == ERROR_SUCCESS; i++, letters = 256) {
        WCHAR sub[300];
        HKEY roots;
        if (_snwprintf_s(sub, 300, _TRUNCATE, L"%ls\\UserSyncRoots", name) < 0 || RegOpenKeyExW(all, sub, 0, KEY_READ | KEY_WOW64_64KEY, &roots) != ERROR_SUCCESS) continue;
        WCHAR who[256], path[MAX_PATH + 1];
        for (DWORD k = 0;; k++) {
            DWORD who_n = 256, bytes = MAX_PATH * sizeof(WCHAR), type = 0;
            LSTATUS got = RegEnumValueW(roots, k, who, &who_n, NULL, &type, (BYTE *)path, &bytes);
            if (got == ERROR_MORE_DATA) continue;
            if (got != ERROR_SUCCESS) break;
            path[bytes / sizeof(WCHAR)] = 0;
            if (type == REG_SZ) add_line(said, "away", path);
        }
        RegCloseKey(roots);
    }
    RegCloseKey(all);
}

uint64_t vein_cloud_folders(const uint8_t *home, size_t n, uint8_t *out, size_t room) {
    (void)home;
    (void)n;
    Said said = { out, room, 0 };
    add_registered(&said);
    const WCHAR *names[] = { L"OneDrive", L"OneDriveConsumer", L"OneDriveCommercial" };
    for (int i = 0; i < 3; i++) {
        WCHAR path[MAX_PATH + 1];
        DWORD n = GetEnvironmentVariableW(names[i], path, MAX_PATH);
        if (n > 0 && n < MAX_PATH) add_line(&said, "away", path);
    }
    // OneDrive offers to take these over, and then they are in its folder. For the user they are still their Desktop and Documents.
    const KNOWNFOLDERID *own[] = { &FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Pictures, &FOLDERID_Downloads, &FOLDERID_Music, &FOLDERID_Videos };
    for (int i = 0; i < 6; i++) {
        WCHAR *path = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(own[i], KF_FLAG_DONT_VERIFY, NULL, &path))) add_line(&said, "own", path);
        CoTaskMemFree(path);
    }
    return said.used;
}

// Listing a folder that is only in the cloud makes its program fetch it, and wait for the network.
uint32_t vein_folder_here(const uint8_t *s, size_t n) {
    WCHAR *path = vein_long_name(vein_utf8_to_wide(s, n));
    DWORD about = path ? GetFileAttributesW(path) : INVALID_FILE_ATTRIBUTES;
    free(path);
    // FILE_ATTRIBUTE_RECALL_ON_OPEN and FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS, which older headers do not name.
    const DWORD away = FILE_ATTRIBUTE_OFFLINE | 0x00040000 | 0x00400000;
    return about != INVALID_FILE_ATTRIBUTES && (about & FILE_ATTRIBUTE_DIRECTORY) && !(about & away);
}

void vein_leave(uint32_t code) { TerminateProcess(GetCurrentProcess(), code); }
