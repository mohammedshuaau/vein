// Writes down what is said, with the speech recognition that is part of Windows and works without the internet (SAPI 5). The better one behind the keys
// Windows+H sends the voice to Microsoft, so it is not used.
#define COBJMACROS
#include "vein_win.h"
#include "../test_store.h"
#include <initguid.h>
#include <objbase.h>
#include <sapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

enum { LONGEST = 5 * 60 * 1000, FINISH = 8000, LET_GO = 3000, WORDS_ROOM = 32768 };
typedef enum { NOTHING, LISTENS, DONE, FAILED_TO } State;
enum { GO_ON, END, THROW_AWAY };

static SRWLOCK g_lock = SRWLOCK_INIT, g_calls = SRWLOCK_INIT;
static WCHAR g_said[WORDS_ROOM], g_guess[1024];
static State g_state;
static HANDLE g_thread, g_stop;
static volatile LONG g_how;
static WCHAR g_engine[600];

// Whether the user or the administrator closed the microphone for ordinary programs, in the settings of Windows.
static int mic_is_closed(void) {
    static const struct { HKEY root; const WCHAR *more; } places[] = { { HKEY_CURRENT_USER, L"" }, { HKEY_CURRENT_USER, L"\\NonPackaged" }, { HKEY_LOCAL_MACHINE, L"" } };
    for (size_t i = 0; i < ARRAYSIZE(places); i++) {
        WCHAR at[200], said[16] = L"";
        DWORD size = sizeof said;
        _snwprintf(at, ARRAYSIZE(at), L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone%ls", places[i].more);
        if (RegGetValueW(places[i].root, at, L"Value", RRF_RT_REG_SZ, NULL, said, &size) == ERROR_SUCCESS && _wcsicmp(said, L"Deny") == 0) return 1;
    }
    return 0;
}

// The recording of a test, which is used instead of the microphone.
static const WCHAR *test_sound(void) { const WCHAR *file = _wgetenv(L"VEIN_SPEECH_FILE"); return file && *file ? file : NULL; }

static int speaks(ISpObjectToken *engine, LANGID wanted, int any_region) {
    ISpDataKey *facts = NULL;
    WCHAR *said = NULL;
    int fits = 0;
    if (SUCCEEDED(ISpObjectToken_OpenKey(engine, L"Attributes", &facts))) {
        // Numbers of languages in hexadecimal, such as "409;9".
        if (SUCCEEDED(ISpDataKey_GetStringValue(facts, L"Language", &said)) && said) {
            for (WCHAR *p = said, *end; *p && !fits; p = *end ? end + 1 : end) {
                LANGID one = (LANGID)wcstoul(p, &end, 16);
                fits = one == wanted || (any_region && PRIMARYLANGID(one) == PRIMARYLANGID(wanted));
                while (*end && *end != L';') end++;
            }
            CoTaskMemFree(said);
        }
        ISpDataKey_Release(facts);
    }
    return fits;
}

// The id of an engine for this language. "en" and the user's own language take any region, "en-GB" only that one.
static int find_engine(LANGID wanted, int any_region, WCHAR *id, size_t room) {
    ISpObjectTokenCategory *kinds = NULL;
    IEnumSpObjectTokens *all = NULL;
    ISpObjectToken *one = NULL;
    id[0] = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_SpObjectTokenCategory, NULL, CLSCTX_INPROC_SERVER, &IID_ISpObjectTokenCategory, (void **)&kinds))) {
        if (SUCCEEDED(ISpObjectTokenCategory_SetId(kinds, SPCAT_RECOGNIZERS, FALSE)) && SUCCEEDED(ISpObjectTokenCategory_EnumTokens(kinds, NULL, NULL, &all))) {
            while (!id[0] && IEnumSpObjectTokens_Next(all, 1, &one, NULL) == S_OK) {
                WCHAR *name = NULL;
                if (speaks(one, wanted, any_region) && SUCCEEDED(ISpObjectToken_GetId(one, &name)) && name) { if (wcslen(name) < room) wcscpy(id, name); CoTaskMemFree(name); }
                ISpObjectToken_Release(one);
            }
            IEnumSpObjectTokens_Release(all);
        }
        ISpObjectTokenCategory_Release(kinds);
    }
    return id[0] != 0;
}

static int engine_for(const uint8_t *language, size_t n) {
    LANGID own = GetUserDefaultUILanguage();
    if (!language || n == 0) return find_engine(own, 0, g_engine, ARRAYSIZE(g_engine)) || find_engine(own, 1, g_engine, ARRAYSIZE(g_engine));
    WCHAR *name = n < LOCALE_NAME_MAX_LENGTH ? vein_utf8_to_wide(language, n) : NULL;
    LANGID wanted = name ? LANGIDFROMLCID(LocaleNameToLCID(name, LOCALE_ALLOW_NEUTRAL_NAMES)) : 0;
    int any = name && !wcschr(name, L'-');
    free(name);
    return wanted && find_engine(wanted, any, g_engine, ARRAYSIZE(g_engine));
}

static IUnknown *open_sound(void) {
    ISpObjectTokenCategory *kinds = NULL;
    ISpObjectToken *token = NULL;
    WCHAR *id = NULL;
    if (test_sound()) {
        ISpStream *file = NULL;
        if (FAILED(CoCreateInstance(&CLSID_SpStream, NULL, CLSCTX_INPROC_SERVER, &IID_ISpStream, (void **)&file))) return NULL;
        if (SUCCEEDED(ISpStream_BindToFile(file, test_sound(), SPFM_OPEN_READONLY, NULL, NULL, 0))) return (IUnknown *)file;
        ISpStream_Release(file);
        return NULL;
    }
    if (SUCCEEDED(CoCreateInstance(&CLSID_SpObjectTokenCategory, NULL, CLSCTX_INPROC_SERVER, &IID_ISpObjectTokenCategory, (void **)&kinds))) {
        if (SUCCEEDED(ISpObjectTokenCategory_SetId(kinds, SPCAT_AUDIOIN, FALSE)) && SUCCEEDED(ISpObjectTokenCategory_GetDefaultTokenId(kinds, &id)) && id
            && SUCCEEDED(CoCreateInstance(&CLSID_SpObjectToken, NULL, CLSCTX_INPROC_SERVER, &IID_ISpObjectToken, (void **)&token)) && FAILED(ISpObjectToken_SetId(token, NULL, id, FALSE))) {
            ISpObjectToken_Release(token);
            token = NULL;
        }
        CoTaskMemFree(id);
        ISpObjectTokenCategory_Release(kinds);
    }
    return (IUnknown *)token;
}

// Takes what the engine heard. `sure`: these words stay, otherwise the next ones take their place.
static void keep(ISpRecoResult *heard, int sure) {
    WCHAR *words = NULL;
    if (!heard || FAILED(ISpRecoResult_GetText(heard, (ULONG)SP_GETWHOLEPHRASE, (ULONG)SP_GETWHOLEPHRASE, TRUE, &words, NULL)) || !words) return;
    AcquireSRWLockExclusive(&g_lock);
    size_t have = wcslen(g_said), more = wcslen(words);
    if (sure) {
        g_guess[0] = 0;
        if (more && have + more + 2 < WORDS_ROOM) { if (have) g_said[have++] = L' '; wcscpy(g_said + have, words); }
    } else lstrcpynW(g_guess, words, ARRAYSIZE(g_guess));
    ReleaseSRWLockExclusive(&g_lock);
    SecureZeroMemory(words, more * sizeof *words);
    CoTaskMemFree(words);
}

// What happened since the last time. 1 when the sound is over.
static int hear(ISpRecoContext *context) {
    SPEVENT one;
    ULONG count = 0;
    int over = 0, fresh = 0;
    memset(&one, 0, sizeof one);
    while (ISpRecoContext_GetEvents(context, 1, &one, &count) == S_OK && count == 1) {
        if (one.eEventId == SPEI_END_SR_STREAM) over = 1;
        if (one.eEventId == SPEI_RECOGNITION || one.eEventId == SPEI_HYPOTHESIS) { keep((ISpRecoResult *)one.lParam, one.eEventId == SPEI_RECOGNITION); fresh = 1; }
        if (one.elParamType == SPET_LPARAM_IS_OBJECT && one.lParam) IUnknown_Release((IUnknown *)one.lParam);
        else if ((one.elParamType == SPET_LPARAM_IS_POINTER || one.elParamType == SPET_LPARAM_IS_STRING) && one.lParam) CoTaskMemFree((void *)one.lParam);
        memset(&one, 0, sizeof one);
    }
    if (fresh) vein_post(EV_SPOKEN);
    return over;
}

// Until the sound is over, the user has enough, or five minutes have gone.
static void follow(ISpRecognizer *engine, ISpRecoContext *context) {
    HANDLE both[2] = { ISpRecoContext_GetNotifyEventHandle(context), g_stop };
    ULONGLONG end = GetTickCount64() + LONGEST;
    int ending = 0;
    for (;;) {
        ULONGLONG now = GetTickCount64();
        DWORD woke = now >= end ? WAIT_TIMEOUT : WaitForMultipleObjects(2, both, FALSE, (DWORD)(end - now));
        if (InterlockedCompareExchange(&g_how, 0, 0) == THROW_AWAY || woke == WAIT_FAILED) break;
        if (woke == WAIT_OBJECT_0) { if (hear(context)) return; continue; }
        if (ending && woke == WAIT_TIMEOUT) break;
        if (ending) continue;
        // The microphone closes, and what it heard before is still worked out.
        ending = 1;
        end = GetTickCount64() + FINISH;
        ISpRecognizer_SetRecoState(engine, SPRST_INACTIVE);
    }
    ISpRecognizer_SetRecoState(engine, SPRST_INACTIVE_WITH_PURGE);
}

static int listen(void) {
    ISpRecognizer *engine = NULL;
    ISpObjectToken *which = NULL;
    ISpRecoContext *context = NULL;
    ISpRecoGrammar *grammar = NULL;
    IUnknown *sound = open_sound();
    const ULONGLONG wanted = SPFEI(SPEI_RECOGNITION) | SPFEI(SPEI_HYPOTHESIS) | SPFEI(SPEI_END_SR_STREAM);
    int ok = sound && SUCCEEDED(CoCreateInstance(&CLSID_SpObjectToken, NULL, CLSCTX_INPROC_SERVER, &IID_ISpObjectToken, (void **)&which)) && SUCCEEDED(ISpObjectToken_SetId(which, NULL, g_engine, FALSE))
        && SUCCEEDED(CoCreateInstance(&CLSID_SpInprocRecognizer, NULL, CLSCTX_INPROC_SERVER, &IID_ISpRecognizer, (void **)&engine)) && SUCCEEDED(ISpRecognizer_SetRecognizer(engine, which))
        && SUCCEEDED(ISpRecognizer_SetInput(engine, sound, TRUE)) && SUCCEEDED(ISpRecognizer_CreateRecoContext(engine, &context)) && SUCCEEDED(ISpRecoContext_SetNotifyWin32Event(context))
        && SUCCEEDED(ISpRecoContext_SetInterest(context, wanted, wanted)) && SUCCEEDED(ISpRecoContext_CreateGrammar(context, 1, &grammar)) && SUCCEEDED(ISpRecoGrammar_LoadDictation(grammar, NULL, SPLO_STATIC))
        && SUCCEEDED(ISpRecoGrammar_SetDictationState(grammar, SPRS_ACTIVE));
    if (ok) follow(engine, context);
    if (grammar) ISpRecoGrammar_Release(grammar);
    if (context) ISpRecoContext_Release(context);
    if (engine) ISpRecognizer_Release(engine);
    if (which) ISpObjectToken_Release(which);
    if (sound) IUnknown_Release(sound);
    return ok;
}

static void forget(void) { SecureZeroMemory(g_said, sizeof g_said); SecureZeroMemory(g_guess, sizeof g_guess); }

static DWORD WINAPI run(LPVOID with) {
    (void)with;
    HRESULT ready = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int ok = listen();
    if (SUCCEEDED(ready)) CoUninitialize();
    AcquireSRWLockExclusive(&g_lock);
    int thrown = InterlockedCompareExchange(&g_how, 0, 0) == THROW_AWAY;
    if (thrown) forget();
    // Words that the engine was still not sure of are better than none.
    else if (g_guess[0]) { size_t have = wcslen(g_said); _snwprintf(g_said + have, WORDS_ROOM - have - 1, L"%ls%ls", have ? L" " : L"", g_guess); g_guess[0] = 0; }
    g_state = thrown ? NOTHING : ok ? DONE : FAILED_TO;
    ReleaseSRWLockExclusive(&g_lock);
    if (!thrown) vein_post(EV_SPOKEN);
    return 0;
}

static int32_t begin(const uint8_t *language, size_t n) {
    if (vein_test_mode() && !test_sound()) return 0;
    if (g_thread) {
        AcquireSRWLockShared(&g_lock);
        int busy = g_state == LISTENS && InterlockedCompareExchange(&g_how, 0, 0) == GO_ON;
        ReleaseSRWLockShared(&g_lock);
        if (busy || WaitForSingleObject(g_thread, LET_GO) != WAIT_OBJECT_0) return 0;
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    if (!test_sound() && mic_is_closed()) return -1;
    HRESULT ready = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int engine = engine_for(language, n), sound = 0;
    IUnknown *input = engine ? open_sound() : NULL;
    if (input) { sound = 1; IUnknown_Release(input); }
    if (SUCCEEDED(ready)) CoUninitialize();
    if (!engine) return -3;
    if (!g_stop) g_stop = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!sound || !g_stop) return 0;
    ResetEvent(g_stop);
    InterlockedExchange(&g_how, GO_ON);
    AcquireSRWLockExclusive(&g_lock);
    forget();
    g_state = LISTENS;
    ReleaseSRWLockExclusive(&g_lock);
    g_thread = CreateThread(NULL, 0, run, NULL, 0, NULL);
    if (!g_thread) g_state = NOTHING;
    return g_thread != NULL;
}

int32_t vein_dictate(uint32_t how, const uint8_t *language, size_t n) {
    AcquireSRWLockExclusive(&g_calls);
    int32_t said = 1;
    if (how == 1) said = begin(language, n);
    else {
        AcquireSRWLockExclusive(&g_lock);
        int on = g_state == LISTENS;
        InterlockedExchange(&g_how, how == 2 ? THROW_AWAY : END);
        if (how == 2) { forget(); g_state = NOTHING; }
        ReleaseSRWLockExclusive(&g_lock);
        if (on) SetEvent(g_stop);
        else if (how != 2) said = 0;
    }
    ReleaseSRWLockExclusive(&g_calls);
    return said;
}

uint64_t vein_spoken_words(uint8_t *out, uint64_t room) {
    static const char *const heads[] = { "", "on\n", "done\n", "bad\n" };
    uint64_t need = 0;
    AcquireSRWLockShared(&g_lock);
    if (g_state != NOTHING) {
        const WCHAR *parts[3] = { g_said, g_said[0] && g_guess[0] ? L" " : L"", g_guess };
        const char *head = heads[g_state];
        need = strlen(head);
        for (int i = 0; i < 3; i++) if (parts[i][0]) need += (uint64_t)WideCharToMultiByte(CP_UTF8, 0, parts[i], (int)wcslen(parts[i]), NULL, 0, NULL, NULL);
        if (out && need <= room) {
            size_t at = strlen(head);
            memcpy(out, head, at);
            for (int i = 0; i < 3; i++) if (parts[i][0]) at += (size_t)WideCharToMultiByte(CP_UTF8, 0, parts[i], (int)wcslen(parts[i]), (char *)out + at, (int)(room - at > INT_MAX ? INT_MAX : room - at), NULL, NULL);
        }
    }
    ReleaseSRWLockShared(&g_lock);
    return need;
}
