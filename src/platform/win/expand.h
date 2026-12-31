// What expand.c asks about a field and a key (expand_field.c).
#pragma once
#include "vein_win.h"

// Around the use of the others, on the thread that uses them.
void vein_field_begin(void);
void vein_field_end(void);
// Whether a window is a field of Windows that shows dots. Quick, for every key.
int vein_hides_letters(HWND focus);
// The same for fields that apps and web pages draw themselves. Can take a second, for a keyword only. 1 also when nobody can tell.
int vein_is_secret_field(HWND focus);
// What a key writes with the keyboard that `focus` uses: how many units, 0 for none. An accent that waits for its letter stays in `dead`.
int vein_letters_of(DWORD vk, DWORD scan, int shift, int ctrl, int alt, int caps, HWND focus, WCHAR *dead, WCHAR *out, int room);
// Puts a waiting accent and the `n` units after it together, as every app does. `out` has room for one more.
int vein_after_accent(WCHAR accent, WCHAR *out, int n);
