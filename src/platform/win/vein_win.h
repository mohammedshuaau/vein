// Shared header for the Windows native layer. Every exported function is listed in src/platform/native.blood.
#pragma once
#define WIN32_LEAN_AND_MEAN
// Every call here takes wide text, also the names that only a macro gives.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
// Lengths are checked where text is copied. The other functions that the compiler proposes exist only here.
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <windows.h>
#include <stddef.h>
#include <stdint.h>

enum { EV_TOGGLE = 1, EV_SETTINGS = 2, EV_QUIT = 3, EV_WORK = 4, EV_RECORDED = 5, EV_LOOK = 6, EV_OPEN = 7, EV_CLIP = 8, EV_FOCUS = 9,
    EV_CLOCK = 11, EV_COLOUR = 12, EV_FRONT = 13, EV_MENU = 14, EV_EXPAND = 15, EV_SPOKEN = 16 };

void vein_post(uint32_t event);
HWND vein_panel_hwnd(void);
// Why nobody can see the screen, for counting which app is in front (front.c).
enum { AWAY_SLEEP = 1, AWAY_LOCKED = 2, AWAY_DARK = 4 };
void vein_front_away(int why, int on);
// Whether this message of a window says that the computer was locked or its screen went off, and tells front.c.
int vein_front_heard(UINT message, WPARAM wp, LPARAM lp);
// Asks Windows for those messages. The window must stay.
void vein_front_listen(HWND window);
WCHAR *vein_utf8_to_wide(const uint8_t *s, size_t n);
// Wide text as UTF-8. When it does not fit, `out` is empty and the answer 0.
int vein_to_utf8(const WCHAR *wide, char *out, size_t room);
// The last part of a path.
const WCHAR *vein_leaf(const WCHAR *path);
// The program that a window belongs to: its number and file, also for apps of the Store. 0 for Vein itself and what may not be asked.
DWORD vein_owner(HWND window, WCHAR *path, DWORD letters);
// Its name without the ending.
int vein_owner_name(HWND window, char *out, size_t room);
int vein_owner_label(HWND window, char *out, size_t room);
// The title of a window on one line. A letter takes at most three bytes for each of its halves.
enum { TITLE_LETTERS = 256, TITLE_ROOM = TITLE_LETTERS * 3 + 1 };
int vein_title(HWND window, char *out);
void vein_inherit_rights(WCHAR *path);
// An ordinary window of another program: seen, with a title, and no part of the desktop itself.
int vein_is_plain(HWND window);
// The window that a command is about. While Vein is in front that is the one that was before Vein came.
HWND vein_target(void);
// Whether this is the bar with the icons of apps, or what opens out of it.
int vein_is_taskbar(HWND window);
int vein_is_away(HWND window);
int vein_from_taskbar(void);
void vein_note_shortcut(void);
// Waits until the keys of a shortcut are let go. 0 when somebody holds them on.
int vein_keys_let_go(void);
// Called right before Vein comes to the front.
void vein_note_target(void);
// Makes a place larger by the border that Windows adds to this window and nobody sees.
void vein_add_unseen_border(HWND window, int *x, int *y, int *w, int *h);
// The same path in the form that has no limit of 260 letters. Takes and gives memory to be freed.
WCHAR *vein_long_name(WCHAR *path);
// Whether the user switched off a program that starts at login, in the settings of Windows, which keep that apart from the entry itself.
int vein_switched_off(HKEY root, const WCHAR *name);
// The file of a program.
int vein_program_path(DWORD pid, WCHAR *path, DWORD letters);
// The name that belongs to the place of Vein's data, by which a second start finds the first.
extern WCHAR vein_window_name[64];

uint32_t vein_is_dark(void);
// One emoji in colour, side x side as straight RGBA. The answer is that of vein_app_picture. COM must be ready on this thread.
uint64_t vein_emoji_picture(const uint8_t *emoji, size_t n, uint32_t side, uint8_t *out, size_t room);
// Colours that were multiplied by how solid a dot is, in the order of Windows, become straight RGBA.
void vein_straighten(uint8_t *dots, size_t count);

// Vein's own icon, `side` dots wide, to be destroyed. NULL when Windows cannot make it.
HICON vein_own_icon(int side);
// How wide an icon beside the clock is now.
int vein_tray_side(void);
// Gives Vein's icon to all its windows. Called when there is one.
void vein_wear_icon(void);

// Another program can have the clipboard open for a moment, so it is tried a few times, 10 ms apart.
BOOL vein_open_clipboard(int tries);
// The same for reading. Not while the program that copied hangs: it may still have to give what it copied, and Windows would wait for it without end, with the
// clipboard closed to everybody.
BOOL vein_open_clipboard_to_read(int tries);
void vein_close_clipboard(void);

// Pictures of the clipboard (clipboard_image.c). A copy of a PNG, or of the plain pixels that Windows calls DIB, as a file in memory.
uint8_t *vein_image_file(const void *data, size_t size, int is_dib, size_t *file_size);
// Keeps such a file until it is saved, and takes it over then. 0 when too many wait already.
int vein_hold_image(uint8_t *file, size_t size);
// The files on a clipboard that is open, one path a line, to be freed.
WCHAR *vein_dropped(int *letters);
// The picture at a path as a PNG and as plain pixels, both to be freed.
int vein_image_for_clipboard(const uint8_t *s, size_t n, uint8_t **png, size_t *png_size, uint8_t **dib, size_t *dib_size);
