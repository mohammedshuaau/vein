// One pending directory read, filtered to the chosen file. Wait for cancellation before freeing its buffer.
#include "vein_win.h"
#include <stdlib.h>
#include <wchar.h>

static HANDLE directory = INVALID_HANDLE_VALUE, stopped, listener;
static OVERLAPPED read_op;
static DWORD buffer[4096];
static WCHAR *full_name, *leaf;

static BOOL arm(void) {
    ResetEvent(read_op.hEvent);
    DWORD mask = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
    return ReadDirectoryChangesW(directory, buffer, sizeof buffer, FALSE, mask, NULL, &read_op, NULL);
}

static BOOL includes_file(DWORD bytes) {
    DWORD offset = 0;
    // Buffer overflow invalidates the watch. Ask for review even if the exact event was lost.
    if (!bytes || bytes > sizeof buffer) return TRUE;
    while (offset < bytes) {
        DWORD header = (DWORD)offsetof(FILE_NOTIFY_INFORMATION, FileName);
        if (bytes - offset < header) return TRUE;
        FILE_NOTIFY_INFORMATION *info = (FILE_NOTIFY_INFORMATION *)((BYTE *)buffer + offset);
        if (info->FileNameLength > bytes - offset - header) return TRUE;
        if (CompareStringOrdinal(info->FileName, (int)(info->FileNameLength / sizeof(WCHAR)), leaf, -1, TRUE) == CSTR_EQUAL) return TRUE;
        if (!info->NextEntryOffset) break;
        if (info->NextEntryOffset > bytes - offset || info->NextEntryOffset % sizeof(DWORD)) return TRUE;
        offset += info->NextEntryOffset;
    }
    return FALSE;
}

static DWORD WINAPI listen_once(void *value) {
    HANDLE events[] = {stopped, read_op.hEvent};
    for (;;) {
        DWORD result = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (result == WAIT_OBJECT_0) return 0;
        DWORD bytes = 0;
        if (result != WAIT_OBJECT_0 + 1 || !GetOverlappedResult(directory, &read_op, &bytes, FALSE) ||
            includes_file(bytes) || !arm()) break;
    }
    vein_post(0x80000000u | (uint32_t)(uintptr_t)value);
    return 0;
}

void vein_watch_file_end(void) {
    if (listener) {
        SetEvent(stopped);
        WaitForSingleObject(listener, INFINITE);
        CloseHandle(listener);
        listener = NULL;
    }
    if (directory != INVALID_HANDLE_VALUE) {
        if (read_op.hEvent && CancelIoEx(directory, &read_op)) {
            DWORD bytes;
            GetOverlappedResult(directory, &read_op, &bytes, TRUE);
        }
        CloseHandle(directory);
        directory = INVALID_HANDLE_VALUE;
    }
    if (read_op.hEvent) CloseHandle(read_op.hEvent);
    ZeroMemory(&read_op, sizeof read_op);
    if (stopped) CloseHandle(stopped);
    stopped = NULL;
    free(full_name);
    full_name = leaf = NULL;
}

int32_t vein_watch_file(const uint8_t *path, size_t n, uint32_t id) {
    vein_watch_file_end();
    if (!n) return 1;
    if (!path || n < 4 || n > 4095 || path[1] != ':' || (path[2] != '/' && path[2] != '\\')) return 0;
    full_name = vein_utf8_to_wide(path, n);
    if (!full_name) return 0;
    for (WCHAR *p = full_name; *p; ++p) if (*p == L'/') *p = L'\\';
    WCHAR drive[] = {full_name[0], L':', L'\\', 0};
    if (GetDriveTypeW(drive) == DRIVE_REMOTE) goto fail;
    DWORD attr = GetFileAttributesW(full_name);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE))) goto fail;
    WCHAR *separator = wcsrchr(full_name, L'\\');
    if (!separator || !separator[1]) goto fail;
    leaf = separator + 1;
    *separator = 0;
    directory = CreateFileW(separator == full_name + 2 ? drive : full_name, FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    stopped = CreateEventW(NULL, TRUE, FALSE, NULL);
    read_op.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (directory == INVALID_HANDLE_VALUE || !stopped || !read_op.hEvent || !arm()) goto fail;
    listener = CreateThread(NULL, 0, listen_once, (void *)(uintptr_t)id, 0, NULL);
    if (listener) return 1;
fail:
    vein_watch_file_end();
    return 0;
}
