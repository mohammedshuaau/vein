// System controls (`SYS-01`..`SYS-26`) on Linux via direct `execvp` (never via shell).
#include "vein_linux.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum {
    SYS_SHUTDOWN = 1, SYS_RESTART = 2, SYS_SLEEP = 3, SYS_LOGOUT = 4, SYS_LOCK = 5, SYS_DARK_MODE = 6,
    SYS_DISPLAY_OFF = 7, SYS_STAGE_MANAGER = 8, SYS_MEDIA_PLAY = 9, SYS_MEDIA_NEXT = 10, SYS_MEDIA_PREV = 11,
    SYS_VOL_UP = 12, SYS_VOL_DOWN = 13, SYS_VOL_MUTE = 14, SYS_MIC_MUTE = 15, SYS_WIFI_TOGGLE = 16,
    SYS_EMPTY_TRASH = 17, SYS_EJECT_DISKS = 18, SYS_SHOW_DESKTOP = 19, SYS_DARK_ON = 20, SYS_DARK_OFF = 21,
    SYS_HIDDEN_FILES = 22, SYS_QUIT_FRONT = 23, SYS_QUIT_ALL = 24, SYS_RESTART_FRONT = 25,
    SYS_HIDE_FRONT = 26, SYS_HIDE_OTHERS = 27, SYS_SHOW_ALL = 28
};

// The desktop can ask for a password before it does this, and a full trash takes its time.
enum { QUICK_MS = 10000, PATIENCE_MS = 120000 };

// Set when a program for it is not installed. The user can do something about that, so it has an answer of its own.
static _Thread_local int t_missing;
enum { NEEDS_PROGRAM = 8 };

static int32_t run_within(int limit_ms, char *const argv[]) {
    Ask a = { .limit_ms = limit_ms };
    int end = vein_ask(argv, &a);
    if (end == 127) t_missing = 1;
    return end == 0;
}
static int32_t run(char *const argv[]) { return run_within(QUICK_MS, argv); }

// What a program says, as far as it fits. Empty when it could not.
static const char *told(char *const argv[], char *out, size_t cap) {
    Ask a = { .out = out, .room = cap, .limit_ms = 5000 };
    int end = vein_ask(argv, &a);
    if (end == 127) t_missing = 1;
    if (end != 0) out[0] = 0;
    return out;
}

static int desktop_is(const char *name) { const char *now = getenv("XDG_CURRENT_DESKTOP"); return now && strcasestr(now, name) != NULL; }

// Someone walks away from the computer after this, so it only counts when the session says that it is locked.
static int32_t lock_screen(void) {
    char *id = getenv("XDG_SESSION_ID"), said[64];
    if (!run(id && *id ? (char *[]){ "loginctl", "lock-session", id, NULL } : (char *[]){ "loginctl", "lock-session", NULL })) return 0;
    char *ask[] = { "loginctl", "show-session", id && *id ? id : "auto", "-p", "LockedHint", "--value", NULL };
    for (int i = 0; i < 20; i++) { if (strncmp(told(ask, said, sizeof said), "yes", 3) == 0) return 1; usleep(100000); }
    return 0;
}

// Only this session, and by the desktop itself where it can, so that open apps are asked. Other sessions of the user, as over SSH, go on.
static int32_t log_out(void) {
    if (desktop_is("GNOME") && run((char *[]){ "gnome-session-quit", "--logout", "--no-prompt", NULL })) return 1;
    if (desktop_is("KDE") && (run((char *[]){ "qdbus6", "org.kde.Shutdown", "/Shutdown", "logout", NULL }) || run((char *[]){ "qdbus", "org.kde.Shutdown", "/Shutdown", "logout", NULL }))) return 1;
    if (desktop_is("sway") && run((char *[]){ "swaymsg", "exit", NULL })) return 1;
    char *id = getenv("XDG_SESSION_ID");
    return id && *id ? run((char *[]){ "loginctl", "terminate-session", id, NULL }) : 0;
}

static int32_t set_dark(int dark) { return run((char *[]){ "gsettings", "set", "org.gnome.desktop.interface", "color-scheme", dark ? "prefer-dark" : "default", NULL }); }

// The window in front once Vein is gone, for a program that closes or hides it.
static int32_t to_window(int close) {
    unsigned long window = vein_free_window();
    char id[32];
    if (!window) return 0;
    snprintf(id, sizeof id, close ? "0x%lx" : "%lu", window);
    return run(close ? (char *[]){ "wmctrl", "-i", "-c", id, NULL } : (char *[]){ "xdotool", "windowminimize", id, NULL });
}

static int32_t act(uint32_t action) {
    char now[64];
    switch (action) {
        case SYS_SHUTDOWN: return run_within(PATIENCE_MS, (char *[]){ "systemctl", "poweroff", NULL });
        case SYS_RESTART: return run_within(PATIENCE_MS, (char *[]){ "systemctl", "reboot", NULL });
        case SYS_SLEEP: return run_within(PATIENCE_MS, (char *[]){ "systemctl", "suspend", NULL });
        case SYS_LOGOUT: return log_out();
        case SYS_LOCK: return lock_screen();
        case SYS_DARK_MODE: return set_dark(!strstr(told((char *[]){ "gsettings", "get", "org.gnome.desktop.interface", "color-scheme", NULL }, now, sizeof now), "prefer-dark"));
        case SYS_DARK_ON: return set_dark(1);
        case SYS_DARK_OFF: return set_dark(0);
        case SYS_DISPLAY_OFF: return run((char *[]){ "xset", "dpms", "force", "off", NULL });
        case SYS_MEDIA_PLAY: return run((char *[]){ "playerctl", "play-pause", NULL });
        case SYS_MEDIA_NEXT: return run((char *[]){ "playerctl", "next", NULL });
        case SYS_MEDIA_PREV: return run((char *[]){ "playerctl", "previous", NULL });
        case SYS_VOL_UP: return run((char *[]){ "wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@", "5%+", NULL });
        case SYS_VOL_DOWN: return run((char *[]){ "wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "5%-", NULL });
        case SYS_VOL_MUTE: return run((char *[]){ "wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle", NULL });
        case SYS_MIC_MUTE: return run((char *[]){ "wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle", NULL });
        case SYS_WIFI_TOGGLE: {
            int on = strncmp(told((char *[]){ "nmcli", "radio", "wifi", NULL }, now, sizeof now), "enabled", 7) == 0;
            return now[0] ? run((char *[]){ "nmcli", "radio", "wifi", on ? "off" : "on", NULL }) : 0;
        }
        case SYS_EMPTY_TRASH: return run_within(PATIENCE_MS, (char *[]){ "gio", "trash", "--empty", NULL });
        case SYS_SHOW_DESKTOP: return run((char *[]){ "wmctrl", "-k", "on", NULL });
        case SYS_HIDDEN_FILES: {
            // The file manager of GNOME reads the newer one, and older programs the other.
            char *const newer = "org.gtk.gtk4.Settings.FileChooser", *const older = "org.gtk.Settings.FileChooser";
            char *from = told((char *[]){ "gsettings", "get", newer, "show-hidden", NULL }, now, sizeof now)[0] ? newer : older;
            int on = strstr(told((char *[]){ "gsettings", "get", from, "show-hidden", NULL }, now, sizeof now), "true") != NULL;
            int32_t done = run((char *[]){ "gsettings", "set", newer, "show-hidden", on ? "false" : "true", NULL });
            return run((char *[]){ "gsettings", "set", older, "show-hidden", on ? "false" : "true", NULL }) || done;
        }
        case SYS_QUIT_FRONT: return to_window(1);
        case SYS_HIDE_FRONT: return to_window(0);
        default: return 0;
    }
}

int32_t vein_system_action(uint32_t action) {
    t_missing = 0;
    int32_t done = act(action);
    return done == 0 && t_missing ? NEEDS_PROGRAM : done;
}

int32_t vein_quit_app(const uint8_t *name, uint64_t len) {
    // The system keeps only so many letters of the name of a program.
    enum { KEPT = 15 };
    if (!name || len == 0 || len > 64) return 0;
    char safe[KEPT + 1];
    for (uint64_t i = 0; i < len; i++) {
        char c = (char)name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return 0;
        if (i < KEPT) safe[i] = c;
    }
    safe[len < KEPT ? len : KEPT] = 0;
    // Behind the two dashes nothing is an option any more. A dot stands for any sign to this program, which can only be the same name with another one there.
    return run((char *[]){ "pkill", "-x", "-i", "--", safe, NULL });
}
