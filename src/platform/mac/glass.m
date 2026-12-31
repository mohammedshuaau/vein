// The glass behind the launcher.
#import "vein_mac.h"

// Apple's Liquid Glass (macOS 26), or the older window blur before it, behind the launcher. The
// window never changes size: only this view grows and shrinks, animated by the system compositor,
// so opening the results costs no redraw of the window behind them.
static NSView *g_glass;
static uint32_t g_glass_kind;

NSWindow *panel_window(void) {
    for (NSWindow *w in NSApp.windows) if ([w isKindOfClass:NSPanel.class] && [w.title isEqual:@"Vein"]) return w;
    return nil;
}

// kind: 0 none, 1 regular, 2 clear. Sizes are in points, measured from the window's top.
// Returns 1 when the system is drawing glass.
uint32_t vein_glass(uint32_t kind, uint32_t dark, float height, float radius, uint32_t animate) {
    NSWindow *window = panel_window();
    NSView *root = window.contentView;
    if (!root) return 0;
    NSView *canvas = nil;
    for (NSView *view in root.subviews) if (view.acceptsFirstResponder && !canvas) canvas = view;
    if (!canvas) return 0;
    // Blood puts an opaque backing under its drawing; the launcher is see-through.
    for (NSView *view in root.subviews) { if (view == canvas) break; if (view != g_glass) view.hidden = YES; }
    if (g_glass && g_glass_kind != kind) { [g_glass removeFromSuperview]; g_glass = nil; }
    g_glass_kind = kind;
    // macOS works out a window's shadow now and then, not on every frame, so a panel that shrinks leaves
    // the outline of its old shape behind. The rim sets the panel apart instead.
    window.hasShadow = NO;
    if (NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency) {
        [g_glass removeFromSuperview];
        g_glass = nil;
        kind = 0;
    }
    if (kind == 0) return 0;

    CGFloat w = root.bounds.size.width;
    CGFloat h = MIN((CGFloat)height, root.bounds.size.height);
    if (h < 1.0) h = 1.0;
    CGFloat r = MIN((CGFloat)radius, h / 2.0);
    NSRect frame = NSMakeRect(0, root.bounds.size.height - h, w, h);
    bool fresh = g_glass == nil;
    if (fresh) {
        if (@available(macOS 26.0, *)) {
            NSGlassEffectView *glass = [[NSGlassEffectView alloc] initWithFrame:frame];
            glass.style = kind == 2 ? NSGlassEffectViewStyleClear : NSGlassEffectViewStyleRegular;
            g_glass = glass;
        } else {
            NSVisualEffectView *blur = [[NSVisualEffectView alloc] initWithFrame:frame];
            blur.material = NSVisualEffectMaterialPopover;
            blur.blendingMode = NSVisualEffectBlendingModeBehindWindow;
            blur.state = NSVisualEffectStateActive;
            blur.wantsLayer = YES;
            blur.layer.cornerCurve = kCACornerCurveContinuous;
            blur.layer.masksToBounds = YES;
            g_glass = blur;
        }
        g_glass.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
        [root addSubview:g_glass positioned:NSWindowBelow relativeTo:canvas];
    }
    NSAppearance *look = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    g_glass.appearance = look;
    if (@available(macOS 26.0, *)) ((NSGlassEffectView *)g_glass).cornerRadius = r;
    else g_glass.layer.cornerRadius = r;

    bool resized = fabs(g_glass.frame.size.width - w) > 0.5;
    bool still = fresh || resized || !animate || !window.isVisible || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    if (still) {
        g_glass.frame = frame;
    } else {
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = 0.28;
            context.timingFunction = [CAMediaTimingFunction functionWithControlPoints:0.2f :0.9f :0.25f :1.0f];
            g_glass.animator.frame = frame;
        } completionHandler:nil];
    }
    return 1;
}
