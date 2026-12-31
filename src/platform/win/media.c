// The file tools on Windows. Pictures, documents and video are done by the user's own programs (src/platform/media.blood says which).
// This file reads copied files, carries over the mark of files from the internet, and keeps the answer to "stop".
#include "vein_win.h"
#include <pathcch.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>

static volatile LONG g_stop;

uint32_t vein_media_can(void) { return 1024; }

static _Thread_local uint32_t t_listens;
static volatile LONG g_quit;

uint32_t vein_media_stop(uint32_t how) {
    // Many threads use the same code. "Stop" is meant only for the one of the file tools, and quitting for all.
    if (how == 3) t_listens = 1;
    if (how == 4) InterlockedExchange(&g_quit, 1);
    if (how < 2) InterlockedExchange(&g_stop, (LONG)how);
    return InterlockedCompareExchange(&g_quit, 0, 0) || (t_listens && InterlockedCompareExchange(&g_stop, 0, 0));
}

uint64_t vein_copied_files(uint8_t *out, size_t room) {
    // A test must not look at what someone copied.
    if (getenv("VEIN_PASTEBOARD")) return 0;
    if (!vein_open_clipboard_to_read(20)) return 0;
    int letters = 0;
    WCHAR *all = vein_dropped(&letters);
    vein_close_clipboard();
    int need = all && letters > 0 ? WideCharToMultiByte(CP_UTF8, 0, all, letters, NULL, 0, NULL, NULL) : 0;
    if (out && need > 0 && room >= (size_t)need) WideCharToMultiByte(CP_UTF8, 0, all, letters, (char *)out, need, NULL, NULL);
    free(all);
    return need > 0 ? (uint64_t)need : 0;
}

// The same path in the form that has no limit of 260 letters. In that form Windows resolves nothing, so `..` and double marks go first. Spaces and dots at the
// end of a name stay. Takes and gives memory to be freed.
WCHAR *vein_long_name(WCHAR *path) {
    if (!path) return NULL;
    if (wcslen(path) < 3 || path[1] != L':' || (path[2] != L'\\' && path[2] != L'/')) return path;
    WCHAR *to = path;
    for (const WCHAR *p = path; *p; p++) {
        WCHAR c = *p == L'/' ? L'\\' : *p;
        if (c != L'\\' || to == path || to[-1] != L'\\') *to++ = c;
    }
    *to = 0;
    PWSTR plain = NULL;
    if (FAILED(PathAllocCanonicalize(path, PATHCCH_ALLOW_LONG_PATHS | PATHCCH_DO_NOT_NORMALIZE_SEGMENTS, &plain))) return path;
    // Only a long path gets the mark by itself, and a short folder can hold long ones.
    const WCHAR *mark = wcsncmp(plain, L"\\\\?\\", 4) == 0 ? L"" : L"\\\\?\\";
    WCHAR *whole = (WCHAR *)malloc((wcslen(plain) + 5) * sizeof(WCHAR));
    if (whole) { wcscpy(whole, mark); wcscat(whole, plain); }
    LocalFree(plain);
    free(path);
    return whole;
}

static int mark_file(const WCHAR *path, const char *mark, DWORD size) {
    size_t n = wcslen(path);
    WCHAR *stream = (WCHAR *)malloc((n + 20) * sizeof(WCHAR));
    if (!stream) return 0;
    memcpy(stream, path, n * sizeof(WCHAR));
    wcscpy(stream + n, L":Zone.Identifier");
    // A file that is only for reading refuses this too, so that is lifted for a moment.
    DWORD about = GetFileAttributesW(path);
    int fixed = about != INVALID_FILE_ATTRIBUTES && (about & FILE_ATTRIBUTE_READONLY);
    if (fixed) SetFileAttributesW(path, about & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    HANDLE file = CreateFileW(stream, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(stream);
    if (fixed) SetFileAttributesW(path, about);
    if (file == INVALID_HANDLE_VALUE) return 0;
    DWORD wrote = 0;
    BOOL ok = WriteFile(file, mark, size, &wrote, NULL) && wrote == size;
    CloseHandle(file);
    return ok;
}

static int mark_all(const WCHAR *path, const char *mark, DWORD size, int depth) {
    DWORD kind = GetFileAttributesW(path);
    if (kind == INVALID_FILE_ATTRIBUTES || depth > 200) return 0;
    if (kind & FILE_ATTRIBUTE_REPARSE_POINT) return 1;
    if (!(kind & FILE_ATTRIBUTE_DIRECTORY)) return mark_file(path, mark, size);
    size_t n = wcslen(path);
    WCHAR *inside = (WCHAR *)malloc((n + 270) * sizeof(WCHAR));
    if (!inside) return 0;
    memcpy(inside, path, n * sizeof(WCHAR));
    wcscpy(inside + n, L"\\*");
    WIN32_FIND_DATAW found;
    HANDLE list = FindFirstFileW(inside, &found);
    int ok = list != INVALID_HANDLE_VALUE;
    while (ok) {
        if (wcscmp(found.cFileName, L".") != 0 && wcscmp(found.cFileName, L"..") != 0) {
            wcscpy(inside + n + 1, found.cFileName);
            ok = mark_all(inside, mark, size, depth + 1);
        }
        if (!FindNextFileW(list, &found)) break;
    }
    if (list != INVALID_HANDLE_VALUE) FindClose(list);
    free(inside);
    return ok;
}

int32_t vein_carry_origin(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    WCHAR *from = vein_long_name(vein_utf8_to_wide(f, fn)), *to = vein_long_name(vein_utf8_to_wide(t, tn));
    int32_t ok = 0;
    if (from && to) {
        size_t n = wcslen(from);
        WCHAR *stream = (WCHAR *)malloc((n + 20) * sizeof(WCHAR));
        if (stream) {
            memcpy(stream, from, n * sizeof(WCHAR));
            wcscpy(stream + n, L":Zone.Identifier");
            HANDLE file = CreateFileW(stream, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            free(stream);
            if (file == INVALID_HANDLE_VALUE) ok = GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_INVALID_NAME;
            else {
                char mark[2048];
                DWORD size = 0;
                ok = ReadFile(file, mark, sizeof mark, &size, NULL) && (size == 0 || mark_all(to, mark, size, 0));
                CloseHandle(file);
            }
        }
    }
    free(from);
    free(to);
    return ok;
}

uint64_t vein_picture_facts(const uint8_t *s, size_t n, uint8_t *out, size_t room) { (void)s; (void)n; (void)out; (void)room; return 0; }
int32_t vein_picture_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn, const uint8_t *p, size_t pn) { (void)f; (void)fn; (void)t; (void)tn; (void)p; (void)pn; return -2; }
int32_t vein_pdf_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn, const uint8_t *p, size_t pn) { (void)f; (void)fn; (void)t; (void)tn; (void)p; (void)pn; return -2; }
void vein_step_back(void) { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST); }

// Files of OneDrive and others can be only a name here, and reading them fetches them.
uint32_t vein_file_here(const uint8_t *s, size_t n) {
    WCHAR *path = vein_long_name(vein_utf8_to_wide(s, n));
    DWORD about = path ? GetFileAttributesW(path) : INVALID_FILE_ATTRIBUTES;
    free(path);
    // FILE_ATTRIBUTE_RECALL_ON_OPEN and FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS, which older headers do not name.
    const DWORD away = FILE_ATTRIBUTE_OFFLINE | 0x00040000 | 0x00400000;
    return about != INVALID_FILE_ATTRIBUTES && !(about & (away | FILE_ATTRIBUTE_DIRECTORY));
}

int32_t vein_words_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) { (void)f; (void)fn; (void)t; (void)tn; return -2; }
int32_t vein_document_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) { (void)f; (void)fn; (void)t; (void)tn; return -2; }
int32_t vein_pdf_pages(const uint8_t *s, size_t n) { (void)s; (void)n; return -2; }

int32_t vein_move_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    WCHAR *from = vein_long_name(vein_utf8_to_wide(f, fn)), *to = vein_long_name(vein_utf8_to_wide(t, tn));
    int32_t answer = -1;
    if (from && to) {
        // Without the flag for replacing, a name that is taken is refused.
        if (MoveFileExW(from, to, 0)) answer = 1;
        else {
            DWORD why = GetLastError();
            answer = why == ERROR_ALREADY_EXISTS || why == ERROR_FILE_EXISTS ? 0 : why == ERROR_NOT_SAME_DEVICE ? -2 : -1;
        }
    }
    free(from);
    free(to);
    return answer;
}

// A read-only mark does not keep a file from moving here.
int32_t vein_land_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    int32_t answer = vein_move_new(f, fn, t, tn);
    WCHAR *to = answer == 1 ? vein_long_name(vein_utf8_to_wide(t, tn)) : NULL;
    if (to) vein_inherit_rights(to);
    free(to);
    return answer;
}

static void loosen_all(const WCHAR *path, int depth) {
    DWORD kind = GetFileAttributesW(path);
    if (kind == INVALID_FILE_ATTRIBUTES || depth > 200) return;
    if (kind & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(path, kind & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    if (!(kind & FILE_ATTRIBUTE_DIRECTORY) || (kind & FILE_ATTRIBUTE_REPARSE_POINT)) return;
    size_t n = wcslen(path);
    WCHAR *inside = (WCHAR *)malloc((n + 270) * sizeof(WCHAR));
    if (!inside) return;
    memcpy(inside, path, n * sizeof(WCHAR));
    wcscpy(inside + n, L"\\*");
    WIN32_FIND_DATAW found;
    HANDLE list = FindFirstFileW(inside, &found);
    if (list != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) continue;
            wcscpy(inside + n + 1, found.cFileName);
            loosen_all(inside, depth + 1);
        } while (FindNextFileW(list, &found));
        FindClose(list);
    }
    free(inside);
}

int32_t vein_loosen(const uint8_t *s, size_t n) {
    WCHAR *path = vein_long_name(vein_utf8_to_wide(s, n));
    if (!path) return 0;
    loosen_all(path, 0);
    free(path);
    return 1;
}
