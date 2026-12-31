// Opening, revealing and copying things.
#import "vein_mac.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static NSString *text_of(const uint8_t *s, size_t n) {
    return [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding];
}

// Opens a file, an app or an address. Returns 0 when `target` is not usable.
int32_t vein_open(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *target = text_of(s, n);
        if (target.length == 0) return 0;
        NSURL *url = [target hasPrefix:@"/"] ? [NSURL fileURLWithPath:target] : [NSURL URLWithString:target];
        if (!url) return 0;
        NSWorkspaceOpenConfiguration *how = [NSWorkspaceOpenConfiguration configuration];
        how.activates = YES;
        if ([target.pathExtension isEqual:@"app"] && url.isFileURL) {
            [NSWorkspace.sharedWorkspace openApplicationAtURL:url configuration:how completionHandler:nil];
        } else {
            [NSWorkspace.sharedWorkspace openURL:url configuration:how completionHandler:nil];
        }
        return 1;
    }
}

int32_t vein_reveal(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *path = text_of(s, n);
        // The system says nothing when it is gone. A link that leads nowhere is still there.
        if (path.length == 0 || ![NSFileManager.defaultManager attributesOfItemAtPath:path error:nil]) return 0;
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:path] ]];
        return 1;
    }
}

// Opens a script in the user's plain text editor. Opening it the usual way could run it in Terminal.
int32_t vein_edit(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *path = text_of(s, n);
        if (path.length == 0) return 0;
        NSURL *editor = [NSWorkspace.sharedWorkspace URLForApplicationToOpenContentType:UTTypePlainText];
        if (!editor) return 0;
        [NSWorkspace.sharedWorkspace openURLs:@[ [NSURL fileURLWithPath:path] ] withApplicationAtURL:editor
            configuration:[NSWorkspaceOpenConfiguration configuration] completionHandler:nil];
        return 1;
    }
}
