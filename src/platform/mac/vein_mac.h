// Shared by the macOS files. The functions Blood calls are listed in src/platform/native.blood.
// The event queue is shared. File watch setup and teardown belong to the serial worker.
#pragma once
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <QuartzCore/QuartzCore.h>
#include <stdint.h>

// Events for the main loop. src/app/effects.blood has the same numbers.
enum { EV_TOGGLE = 1, EV_SETTINGS = 2, EV_QUIT = 3, EV_WORK = 4, EV_RECORDED = 5, EV_LOOK = 6, EV_OPEN = 7, EV_CLIP = 8, EV_FOCUS = 9, EV_URL = 10, EV_CLOCK = 11, EV_COLOUR = 12, EV_FRONT = 13, EV_MENU = 14, EV_EXPAND = 15, EV_SPOKEN = 16 };

void vein_post(uint32_t event);

// Whether a PDF is there with all its pages. In media.m.
BOOL vein_pdf_whole(NSString *path, size_t pages);

// Whether this system can record the screen by itself. In film.m.
BOOL vein_film_ready(void);

// The launcher's window, or nil before it opens.
NSWindow *panel_window(void);

// The clipboard that Vein uses, only to be read on the main thread, and a way to do that from any other. In clipboard.m.
NSPasteboard *vein_board(void);
void vein_on_main(dispatch_block_t work);

// The system keeps Safari and its like in a second place and links to them from the first. Without that place the two paths are the same. The identifier would
// not do: two versions of one app beside each other share it.
static inline NSString *vein_app_place(NSURL *app) {
    NSString *second = @"/System/Volumes/Preboot/Cryptexes/App/System", *path = app.URLByResolvingSymlinksInPath.path;
    return [path hasPrefix:[second stringByAppendingString:@"/"]] ? [path substringFromIndex:second.length] : path;
}

// Whether VoiceOver runs. In menu.m.
uint32_t vein_reader_on(void);
// 2 asks whether the work of this thread is to end: because Vein quits, or on the thread of the file tools after "Stop". In media.m.
uint32_t vein_media_stop(uint32_t how);

// The part of a screen that windows may use, in the coordinates of other apps' windows, the screen that shows most of a window, and moving one. In spaces.m.
CGRect vein_usable_part(NSScreen *screen);
NSScreen *vein_screen_under(CGRect window);
BOOL vein_move_window(AXUIElementRef window, CGRect to);

// The key that gives a letter with Command held, in the keyboard layout that is in use. In keys.m.
int vein_key_for(char letter);
