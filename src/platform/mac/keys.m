// Which key gives a letter. Keys are numbered by their place, and the letter there depends on the keyboard layout in use.
#import "vein_mac.h"
#import <Carbon/Carbon.h>

static int look_in(TISInputSourceRef source, UniChar letter) {
    if (!source) return -1;
    int found = -1;
    CFDataRef data = TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData);
    const UCKeyboardLayout *layout = data ? (const UCKeyboardLayout *)CFDataGetBytePtr(data) : NULL;
    // With Command held first, because some layouts change their letters then. 0 to 50 are the keys with letters.
    for (int pass = 0; layout && pass < 2 && found < 0; pass++) {
        for (UInt16 key = 0; key <= 50 && found < 0; key++) {
            UniChar text[4];
            UniCharCount length = 0;
            UInt32 dead = 0;
            OSStatus done = UCKeyTranslate(layout, key, kUCKeyActionDown, pass == 0 ? (cmdKey >> 8) & 0xFF : 0, LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &dead, 4, &length, text);
            if (done == noErr && length == 1 && text[0] == letter) found = key;
        }
    }
    CFRelease(source);
    return found;
}

// Some layouts have no Latin letters. Then the one counts that the system itself falls back to, and at last the place of the letter on a usual keyboard.
static int look_up(char letter) {
    int found = look_in(TISCopyCurrentKeyboardLayoutInputSource(), (UniChar)letter);
    if (found < 0) found = look_in(TISCopyCurrentASCIICapableKeyboardLayoutInputSource(), (UniChar)letter);
    return found >= 0 ? found : letter == 'q' ? kVK_ANSI_Q : kVK_ANSI_V;
}

// The system answers this on the main thread only.
int vein_key_for(char letter) {
    __block int key = letter == 'q' ? kVK_ANSI_Q : kVK_ANSI_V;
    vein_on_main(^{ key = look_up(letter); });
    return key;
}
