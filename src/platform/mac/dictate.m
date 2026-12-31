// Writing down what is said, only on this Mac: recognition that would need Apple's servers is refused. The frameworks are loaded when they are first needed.
#import "vein_mac.h"
#import <AVFoundation/AVFoundation.h>
#import <Speech/Speech.h>
#include <dlfcn.h>
#include <os/lock.h>
#include <stdatomic.h>

enum { DONE = 1, FAILED = 0, NOT_ALLOWED = -1, IMPOSSIBLE = -2, NO_LANGUAGE = -3 };
enum { END = 0, BEGIN = 1, DROP = 2 };
// What the recogniser says when it heard no words at all.
static const NSInteger NOTHING_SAID = 1110;
static const NSUInteger WORDS_MAX = 60000;
static const int64_t LONGEST = 300 * (int64_t)NSEC_PER_SEC, LAST_WORDS = 3 * (int64_t)NSEC_PER_SEC, START_PATIENCE = 5 * (int64_t)NSEC_PER_SEC;

// What Blood may read at any time.
static os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
static NSString *g_state, *g_said;

@interface VeinDictation : NSObject
@property (nonatomic, strong) SFSpeechRecognizer *recogniser;
@property (nonatomic, strong) SFSpeechAudioBufferRecognitionRequest *request;
@property (nonatomic, strong) SFSpeechRecognitionTask *task;
@property (nonatomic, strong) AVAudioEngine *engine;
@property (nonatomic, strong) id watcher;
@property (nonatomic, copy) NSString *kept, *last;
@property (nonatomic) BOOL paused, ending, listens;
@end
@implementation VeinDictation
@end

// Only used on the queue below.
static VeinDictation *g_now;

static dispatch_queue_t work_queue(void) {
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ queue = dispatch_queue_create("vein.dictation", DISPATCH_QUEUE_SERIAL); });
    return queue;
}

static void tell(NSString *state, NSString *words) {
    if (words.length > WORDS_MAX) words = [words substringWithRange:[words rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, WORDS_MAX)]];
    os_unfair_lock_lock(&g_lock);
    g_state = state;
    g_said = [words copy];
    os_unfair_lock_unlock(&g_lock);
    if (state) vein_post(EV_SPOKEN);
}

static NSString *joined(NSString *kept, NSString *more) {
    if (kept.length == 0 || more.length == 0) return kept.length ? kept : more ?: @"";
    return [NSString stringWithFormat:@"%@ %@", kept, more];
}

// After a pause some versions of the system go on with all words so far, and others begin anew. Words that begin like the ones before are the same ones.
static BOOL begins_anew(NSString *before, NSString *after) {
    if (before.length == 0) return NO;
    NSString *same = [before commonPrefixWithString:after options:NSCaseInsensitiveSearch];
    return same.length * 2 < before.length;
}

static void take_words(VeinDictation *d, NSString *text, BOOL pause) {
    if (text.length == 0) return;
    if (d.paused && begins_anew(d.last, text)) d.kept = joined(d.kept, d.last);
    d.last = text;
    d.paused = pause;
}

static void stop_sound(VeinDictation *d) {
    if (d.watcher) { [NSNotificationCenter.defaultCenter removeObserver:d.watcher]; d.watcher = nil; }
    if (!d.listens) return;
    d.listens = NO;
    [d.engine.inputNode removeTapOnBus:0];
    [d.engine stop];
    [d.request endAudio];
}

static void finish(VeinDictation *d, BOOL good) {
    if (g_now != d) return;
    g_now = nil;
    stop_sound(d);
    [d.task cancel];
    NSString *all = joined(d.kept, d.last);
    tell(good || all.length ? @"done" : @"bad", all);
}

// The last words come a moment after the sound has ended, and not always.
static void end_soon(VeinDictation *d) {
    if (g_now != d || d.ending) return;
    if (!d.task) { finish(d, YES); return; }
    d.ending = YES;
    stop_sound(d);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, LAST_WORDS), work_queue(), ^{ finish(d, YES); });
}

static void drop_all(void) {
    VeinDictation *d = g_now;
    g_now = nil;
    if (d) { stop_sound(d); [d.task cancel]; d.kept = d.last = nil; }
    tell(nil, nil);
}

static int32_t listen_now(VeinDictation *d) {
    d.request = [NSClassFromString(@"SFSpeechAudioBufferRecognitionRequest") new];
    d.engine = [NSClassFromString(@"AVAudioEngine") new];
    if (!d.request || !d.engine) return FAILED;
    d.request.shouldReportPartialResults = YES;
    d.request.requiresOnDeviceRecognition = YES;
    d.request.addsPunctuation = YES;
    d.request.taskHint = SFSpeechRecognitionTaskHintDictation;
    @try {
        AVAudioInputNode *input = d.engine.inputNode;
        AVAudioFormat *format = [input outputFormatForBus:0];
        // Without a microphone the format is empty, and the next line would throw.
        if (format.sampleRate <= 0 || format.channelCount == 0) return FAILED;
        SFSpeechAudioBufferRecognitionRequest *request = d.request;
        [input installTapOnBus:0 bufferSize:4096 format:format block:^(AVAudioPCMBuffer *sound, AVAudioTime *when) { (void)when; [request appendAudioPCMBuffer:sound]; }];
        d.listens = YES;
        [d.engine prepare];
        if (![d.engine startAndReturnError:nil]) { stop_sound(d); return FAILED; }
    } @catch (NSException *odd) { (void)odd; stop_sound(d); return FAILED; }
    d.recogniser.queue = [NSOperationQueue new];
    d.recogniser.queue.underlyingQueue = work_queue();
    d.task = [d.recogniser recognitionTaskWithRequest:d.request resultHandler:^(SFSpeechRecognitionResult *result, NSError *error) {
        if (g_now != d) return;
        if (result) take_words(d, result.bestTranscription.formattedString, result.speechRecognitionMetadata != nil);
        if (error || result.isFinal) finish(d, !error || d.ending || error.code == NOTHING_SAID);
        else if (result) tell(@"on", joined(d.kept, d.last));
    }];
    // Another microphone or none: the engine has stopped by itself.
    d.watcher = [NSNotificationCenter.defaultCenter addObserverForName:@"AVAudioEngineConfigurationChangeNotification" object:d.engine queue:nil
        usingBlock:^(NSNotification *note) { (void)note; dispatch_async(work_queue(), ^{ end_soon(d); }); }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, LONGEST), work_queue(), ^{ end_soon(d); });
    tell(@"on", @"");
    return DONE;
}

// The system ends a program that asks for these without having said why in its Info.plist.
static BOOL says_why(void) {
    for (NSString *key in @[@"NSMicrophoneUsageDescription", @"NSSpeechRecognitionUsageDescription"]) {
        id why = [NSBundle.mainBundle objectForInfoDictionaryKey:key];
        if (![why isKindOfClass:NSString.class] || [why length] == 0) return NO;
    }
    return YES;
}

static BOOL loaded(void) {
    static BOOL there;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        there = dlopen("/System/Library/Frameworks/Speech.framework/Speech", RTLD_LAZY) && dlopen("/System/Library/Frameworks/AVFoundation.framework/AVFoundation", RTLD_LAZY)
            && NSClassFromString(@"SFSpeechRecognizer") && NSClassFromString(@"AVAudioEngine") && NSClassFromString(@"AVCaptureDevice");
    });
    return there;
}

// Languages to try, best first. The user's own can be one that is only there for another country.
static NSArray<NSString *> *languages(NSString *asked, NSArray<NSString *> *own, NSArray<NSString *> *all) {
    if (asked.length) return @[ asked ];
    NSMutableOrderedSet<NSString *> *best = [NSMutableOrderedSet orderedSet];
    NSArray *sorted = [all sortedArrayUsingSelector:@selector(compare:)];
    for (NSString *one in own) {
        NSString *language = [one componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"-_"]].firstObject;
        [best addObject:[one stringByReplacingOccurrencesOfString:@"_" withString:@"-"]];
        if ([language isEqual:@"en"]) [best addObject:@"en-US"];
        for (NSString *other in sorted) if ([other hasPrefix:[language stringByAppendingString:@"-"]]) [best addObject:other];
    }
    return best.array;
}

static SFSpeechRecognizer *recogniser_for(NSString *asked) {
    Class kind = NSClassFromString(@"SFSpeechRecognizer");
    NSMutableArray<NSString *> *all = [NSMutableArray array];
    for (NSLocale *one in [kind supportedLocales]) [all addObject:[one.localeIdentifier stringByReplacingOccurrencesOfString:@"_" withString:@"-"]];
    NSArray<NSString *> *own = [@[ NSLocale.currentLocale.localeIdentifier ] arrayByAddingObjectsFromArray:NSLocale.preferredLanguages];
    for (NSString *name in languages(asked, own, all)) {
        if (![all containsObject:name]) continue;
        SFSpeechRecognizer *one = [[kind alloc] initWithLocale:[NSLocale localeWithLocaleIdentifier:name]];
        if (one.supportsOnDeviceRecognition) return one;
    }
    return nil;
}

// Begins at once, or as soon as the user has answered the system's questions. A no is told as `bad`, and the next try answers that it is not allowed.
static int32_t begin(NSString *language) {
    // The last one still waits for its last words, and its microphone is closed.
    if (g_now) return g_now.ending ? FAILED : DONE;
    if (!says_why() || !loaded()) return IMPOSSIBLE;
    Class speech = NSClassFromString(@"SFSpeechRecognizer"), device = NSClassFromString(@"AVCaptureDevice");
    // The value of AVMediaTypeAudio, whose name would need the framework at the start.
    NSString *const sound = @"soun";
    SFSpeechRecognizerAuthorizationStatus words = (SFSpeechRecognizerAuthorizationStatus)[speech authorizationStatus];
    AVAuthorizationStatus microphone = [device authorizationStatusForMediaType:sound];
    if (words == SFSpeechRecognizerAuthorizationStatusDenied || words == SFSpeechRecognizerAuthorizationStatusRestricted) return NOT_ALLOWED;
    if (microphone == AVAuthorizationStatusDenied || microphone == AVAuthorizationStatusRestricted) return NOT_ALLOWED;
    VeinDictation *d = [VeinDictation new];
    d.recogniser = recogniser_for(language);
    if (!d.recogniser) return NO_LANGUAGE;
    g_now = d;
    if (words == SFSpeechRecognizerAuthorizationStatusAuthorized && microphone == AVAuthorizationStatusAuthorized) {
        int32_t did = listen_now(d);
        if (did != DONE) g_now = nil;
        return did;
    }
    tell(@"on", @"");
    [device requestAccessForMediaType:sound completionHandler:^(BOOL yes) {
        if (!yes) { dispatch_async(work_queue(), ^{ finish(d, NO); }); return; }
        [speech requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus now) {
            dispatch_async(work_queue(), ^{ if (g_now == d && (now != SFSpeechRecognizerAuthorizationStatusAuthorized || listen_now(d) != DONE)) finish(d, NO); });
        }];
    }];
    return DONE;
}

int32_t vein_dictate(uint32_t how, const uint8_t *language, size_t n) {
    @autoreleasepool {
        if (how > DROP || n > 35 || (n && !language)) return FAILED;
        if (how == END) { dispatch_async(work_queue(), ^{ if (g_now) end_soon(g_now); }); return DONE; }
        if (how == DROP) { tell(nil, nil); dispatch_async(work_queue(), ^{ drop_all(); }); return DONE; }
        NSString *name = n ? [[NSString alloc] initWithBytes:language length:n encoding:NSUTF8StringEncoding] : @"";
        if (!name) return NO_LANGUAGE;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        __block _Atomic int32_t answer = FAILED;
        dispatch_async(work_queue(), ^{ @autoreleasepool { atomic_store(&answer, begin(name)); } dispatch_semaphore_signal(done); });
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, START_PATIENCE)) == 0) return atomic_load(&answer);
        // The system's sound does not answer. What begins late ends again at once.
        dispatch_async(work_queue(), ^{ drop_all(); });
        return FAILED;
    }
}

uint64_t vein_spoken_words(uint8_t *out, uint64_t room) {
    @autoreleasepool {
        os_unfair_lock_lock(&g_lock);
        NSString *state = g_state, *words = g_said;
        os_unfair_lock_unlock(&g_lock);
        if (!state) return 0;
        NSData *all = [[NSString stringWithFormat:@"%@\n%@", state, words ?: @""] dataUsingEncoding:NSUTF8StringEncoding];
        if (out && room >= all.length) memcpy(out, all.bytes, all.length);
        return all.length;
    }
}
