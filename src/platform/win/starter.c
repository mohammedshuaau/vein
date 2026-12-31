// The small Vein.exe that people double-click. Vein itself is a console program, because it also talks to other programs through its output, and Windows
// would open a black window for it. This gives it a console without a window, which the programs that Vein starts share.
#include <windows.h>
#include <wchar.h>

#define LINE_MAX_W 4096

int WINAPI wWinMain(HINSTANCE self, HINSTANCE before, PWSTR args, int show) {
    (void)self; (void)before; (void)show;
    // 40 is AVX2. Without it Vein itself would end at once, and say nothing.
    if (!IsProcessorFeaturePresent(40)) {
        MessageBoxW(NULL, L"The processor of this computer is too old for Vein.\n\nIt needs AVX2, which most have since 2013.", L"Vein", MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    WCHAR folder[LINE_MAX_W / 2], line[LINE_MAX_W];
    DWORD n = GetModuleFileNameW(NULL, folder, ARRAYSIZE(folder));
    WCHAR *leaf = n > 0 && n < ARRAYSIZE(folder) ? wcsrchr(folder, L'\\') : NULL;
    if (!leaf) return 1;
    *leaf = 0;
    // A double click wants to see something. Windows itself starts it with --hidden when somebody signs in.
    PCWSTR more = !args[0] ? L" --show" : wcscmp(args, L"--hidden") == 0 ? L"" : args;
    int fits = _snwprintf_s(line, LINE_MAX_W, _TRUNCATE, L"\"%ls\\program\\vein.exe\"%ls%ls", folder, more == args ? L" " : L"", more) > 0;
    STARTUPINFOW how = { .cb = sizeof how };
    PROCESS_INFORMATION made;
    if (!fits || !CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, folder, &how, &made)) {
        MessageBoxW(NULL, L"Vein could not start.\n\nUnpack the whole zip into a folder first, and keep the folder “program” beside Vein.exe.", L"Vein", MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    // A Vein that already runs is asked to come to the front, and only who was just clicked may pass that right on.
    AllowSetForegroundWindow(made.dwProcessId);
    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
    return 0;
}
