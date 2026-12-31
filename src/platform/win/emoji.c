// One emoji in colour, drawn with the emoji font of Windows.
#define COBJMACROS
#include "vein_win.h"
#include <initguid.h>
#include <objbase.h>
#include <wincodec.h>
#include <string.h>

enum { UNITS_MOST = 65, BYTES_MOST = 64 };
#define FONT L"Segoe UI Emoji"

// The headers of Direct2D and DirectWrite are for C++ only. These are the few methods that are needed, by their place in the interface.
#define METHOD(object, place, answer, ...) ((answer (STDMETHODCALLTYPE *)(void *, __VA_ARGS__))(*(void ***)(object))[place])
#define PLAIN(object, place, answer) ((answer (STDMETHODCALLTYPE *)(void *))(*(void ***)(object))[place])
enum {
    WRITE_FONTS = 3, WRITE_FORMAT = 15, WRITE_LAYOUT = 18, FONTS_FAMILY = 4, FONTS_FIND = 5, FAMILY_FONT = 7, FONT_HAS = 12,
    LAYOUT_SET_SIZE = 35, LAYOUT_METRICS = 60, LAYOUT_OVERHANG = 61, DRAW_ON_BITMAP = 13, TARGET_BRUSH = 8, TARGET_DRAW = 28, TARGET_SMOOTH = 34, TARGET_CLEAR = 47, TARGET_BEGIN = 48, TARGET_END = 49
};
typedef struct { UINT32 kind, format, alpha; FLOAT dpi_x, dpi_y; UINT32 usage, level; } TargetWish;
typedef struct { FLOAT x, y; } Point;
typedef struct { FLOAT r, g, b, a; } Colour;
typedef struct { UINT32 from, count; } Range;
typedef struct { FLOAT left, top, width, width_with_spaces, height, room_x, room_y; UINT32 depth, lines; } Metrics;
typedef struct { FLOAT left, top, right, bottom; } Overhang;

HRESULT WINAPI D2D1CreateFactory(int threads, REFIID id, const void *wishes, void **out);
HRESULT WINAPI DWriteCreateFactory(int kind, REFIID id, IUnknown **out);
DEFINE_GUID(ID_DRAWS, 0x06152247, 0x6f50, 0x465a, 0x92, 0x45, 0x11, 0x8b, 0xfd, 0x3b, 0x60, 0x07);
DEFINE_GUID(ID_WRITES, 0xb859ee5a, 0xd838, 0x4b5b, 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48);

static void drop(void *object) { if (object) IUnknown_Release((IUnknown *)object); }

static void *emoji_font(void *writes) {
    void *fonts = NULL, *family = NULL, *font = NULL;
    UINT32 which = 0;
    BOOL there = FALSE;
    if (SUCCEEDED(METHOD(writes, WRITE_FONTS, HRESULT, void **, BOOL)(writes, &fonts, FALSE)) && SUCCEEDED(METHOD(fonts, FONTS_FIND, HRESULT, const WCHAR *, UINT32 *, BOOL *)(fonts, FONT, &which, &there)) && there
        && SUCCEEDED(METHOD(fonts, FONTS_FAMILY, HRESULT, UINT32, void **)(fonts, which, &family)) && FAILED(METHOD(family, FAMILY_FONT, HRESULT, int, int, int, void **)(family, 400, 5, 0, &font))) font = NULL;
    drop(family);
    drop(fonts);
    return font;
}

// The font also has digits, and other fonts would step in for what it lacks.
static int is_emoji(void *writes, const WCHAR *s, UINT32 n) {
    void *font = emoji_font(writes);
    int ok = font != NULL, seen = 0, key = 0, digit = 0;
    for (UINT32 i = 0; i < n && ok; i++) {
        UINT32 c = s[i];
        if (IS_HIGH_SURROGATE(s[i]) && i + 1 < n) { c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00u); i++; }
        // What joins two of them or asks for colour, and the letters that spell the flags of regions.
        if (c == 0x200D || c == 0xFE0F || (c >= 0xE0020 && c <= 0xE007F)) continue;
        BOOL has = FALSE;
        ok = SUCCEEDED(METHOD(font, FONT_HAS, HRESULT, UINT32, BOOL *)(font, c, &has)) && has;
        if ((c >= '0' && c <= '9') || c == '#' || c == '*') digit++;
        else if (c == 0x20E3) key++;
        else if (c >= 0x203C || c == 0xA9 || c == 0xAE) seen++;
        else ok = 0;
    }
    drop(font);
    return ok && (digit ? digit == 1 && key == 1 && !seen : seen && !key);
}

// Makes the drawn part of the emoji fill the square, and says where to begin. 0 for more than one picture: then the font has no joined one.
static int fit(void *layout, UINT32 n, float side, Point *at) {
    Metrics all;
    Overhang over;
    Range every = { 0, n };
    if (FAILED(METHOD(layout, LAYOUT_METRICS, HRESULT, Metrics *)(layout, &all)) || all.width_with_spaces <= 0 || all.width_with_spaces > side * 1.7f) return 0;
    for (int again = 0; again < 2; again++) {
        if (FAILED(METHOD(layout, LAYOUT_OVERHANG, HRESULT, Overhang *)(layout, &over))) return 0;
        // The layout has no size of its own, so what reaches over its edges is everything.
        float wide = over.left + over.right, high = over.top + over.bottom, larger = wide > high ? wide : high;
        if (larger <= 0) return 0;
        *at = (Point){ (side - wide) / 2 + over.left, (side - high) / 2 + over.top };
        if (again == 0 && FAILED(METHOD(layout, LAYOUT_SET_SIZE, HRESULT, FLOAT, Range)(layout, side * side * 0.94f / larger, every))) return 0;
    }
    return 1;
}

static int draw(void *writes, void *draws, IWICBitmap *picture, const WCHAR *s, UINT32 n, float side) {
    void *format = NULL, *layout = NULL, *target = NULL, *brush = NULL;
    // 87 and 1: blue, green, red and how solid, with the colours already multiplied. 1: drawn by the processor, so no graphics card wakes up.
    const TargetWish wish = { 1, 87, 1, 96, 96, 0, 0 };
    const Colour clear = { 0, 0, 0, 0 }, black = { 0, 0, 0, 1 };
    Point at = { 0, 0 };
    int ok = SUCCEEDED(METHOD(writes, WRITE_FORMAT, HRESULT, const WCHAR *, void *, int, int, int, FLOAT, const WCHAR *, void **)(writes, FONT, NULL, 400, 0, 5, side, L"en-US", &format))
        // 1: never broken into lines, which would happen in a layout without a size.
        && SUCCEEDED(METHOD(format, 5, HRESULT, int)(format, 1))
        && SUCCEEDED(METHOD(writes, WRITE_LAYOUT, HRESULT, const WCHAR *, UINT32, void *, FLOAT, FLOAT, void **)(writes, s, n, format, 0, 0, &layout)) && fit(layout, n, side, &at)
        && SUCCEEDED(METHOD(draws, DRAW_ON_BITMAP, HRESULT, IWICBitmap *, const TargetWish *, void **)(draws, picture, &wish, &target))
        && SUCCEEDED(METHOD(target, TARGET_BRUSH, HRESULT, const Colour *, const void *, void **)(target, &black, NULL, &brush));
    if (ok) {
        PLAIN(target, TARGET_BEGIN, void)(target);
        METHOD(target, TARGET_CLEAR, void, const Colour *)(target, &clear);
        // Smooth in greys. The finer way needs to know what is behind.
        METHOD(target, TARGET_SMOOTH, void, int)(target, 2);
        // 4: in the colours of the font.
        METHOD(target, TARGET_DRAW, void, Point, void *, void *, int)(target, at, layout, brush, 4);
        ok = SUCCEEDED(METHOD(target, TARGET_END, HRESULT, UINT64 *, UINT64 *)(target, NULL, NULL));
    }
    drop(brush);
    drop(target);
    drop(layout);
    drop(format);
    return ok;
}

// Moves what was drawn to the middle, because the font measures the plain letter and not its coloured parts. 0 when nothing has a colour: that is how the
// font writes what it has no picture for, such as MV for the flag of the Maldives.
static int settle(uint8_t *dots, int side) {
    int left = side, top = side, right = -1, bottom = -1, coloured = 0;
    size_t row = (size_t)side * 4;
    for (int y = 0; y < side; y++) for (int x = 0; x < side; x++) {
        const uint8_t *p = dots + (size_t)y * row + x * 4;
        if (!p[3]) continue;
        coloured |= p[0] | p[1] | p[2];
        if (x < left) left = x;
        if (x > right) right = x;
        if (y < top) top = y;
        bottom = y;
    }
    if (!coloured) return 0;
    int dx = (side - 1 - left - right) / 2, dy = (side - 1 - top - bottom) / 2;
    if (dx == 0 && dy == 0) return 1;
    size_t wide = (size_t)(right - left + 1) * 4;
    // Downwards the last row goes first, so none is written over before it was moved.
    for (int i = 0; i <= bottom - top; i++) {
        uint8_t *from = dots + (size_t)(dy > 0 ? bottom - i : top + i) * row + left * 4, *to = from + dy * (ptrdiff_t)row + dx * 4;
        uint8_t kept[256 * 4];
        memcpy(kept, from, wide);
        memset(from, 0, wide);
        memcpy(to, kept, wide);
    }
    return 1;
}

uint64_t vein_emoji_picture(const uint8_t *emoji, size_t n, uint32_t side, uint8_t *out, size_t room) {
    WCHAR s[UNITS_MOST];
    int units = n && n <= BYTES_MOST ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)emoji, (int)n, s, UNITS_MOST) : 0;
    size_t size = (size_t)side * side * 4;
    if (units <= 0 || side == 0 || side > 256 || room < size) return 0;
    IUnknown *writes = NULL;
    void *draws = NULL;
    IWICImagingFactory *pictures = NULL;
    IWICBitmap *picture = NULL;
    // 0 and 0: the font cache is shared with everybody, and drawing happens on this thread only.
    int ok = SUCCEEDED(DWriteCreateFactory(0, &ID_WRITES, &writes)) && is_emoji(writes, s, (UINT32)units) && SUCCEEDED(D2D1CreateFactory(0, &ID_DRAWS, NULL, &draws))
        && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&pictures))
        && SUCCEEDED(IWICImagingFactory_CreateBitmap(pictures, side, side, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &picture))
        && draw(writes, draws, picture, s, (UINT32)units, (float)side) && SUCCEEDED(IWICBitmap_CopyPixels(picture, NULL, side * 4, (UINT)size, out));
    if (ok) { vein_straighten(out, (size_t)side * side); ok = settle(out, (int)side); }
    drop(picture);
    drop(pictures);
    drop(draws);
    drop(writes);
    return ok ? (uint64_t)side << 32 | side : 0;
}
