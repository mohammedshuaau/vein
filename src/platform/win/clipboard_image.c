// Pictures of the clipboard on Windows: kept as PNG files, made small for the list, and put back. The system's own decoder (WIC) does the work.
#define COBJMACROS
#include "vein_win.h"
#include <objbase.h>
#include <wincodec.h>
#include <stdlib.h>
#include <string.h>

enum { WAITING = 4, SMALL = 72 };
static const uint64_t kMostPixels = 67108864, kMostWaiting = 160u * 1024 * 1024;

typedef struct { uint8_t *data; size_t size; } Held;
static SRWLOCK g_lock = SRWLOCK_INIT;
static Held g_held[WAITING];
static size_t g_count;

uint8_t *vein_image_file(const void *data, size_t size, int is_dib, size_t *file_size) {
    size_t head = 0;
    BITMAPFILEHEADER file = { .bfType = 0x4D42 };
    // The decoder would try anything that it knows, so the name of the kind has to be true.
    if (!is_dib && (size < 33 || memcmp(data, "\x89PNG\r\n\x1a\n", 8) != 0)) return NULL;
    if (is_dib) {
        // Plain pixels become a BMP file with fourteen bytes before them, which the system can read.
        const BITMAPINFOHEADER *info = (const BITMAPINFOHEADER *)data;
        if (size < sizeof *info || info->biSize < sizeof *info || info->biSize > size) return NULL;
        uint64_t colours = info->biClrUsed ? info->biClrUsed : info->biBitCount <= 8 ? 1ull << info->biBitCount : 0;
        uint64_t masks = info->biSize == sizeof *info ? (info->biCompression == BI_BITFIELDS ? 12 : info->biCompression == 6 ? 16 : 0) : 0;
        uint64_t start = sizeof file + (uint64_t)info->biSize + masks + colours * 4;
        if (start >= sizeof file + size) return NULL;
        file.bfOffBits = (DWORD)start;
        file.bfSize = (DWORD)(sizeof file + size);
        head = sizeof file;
    }
    uint8_t *copy = (uint8_t *)malloc(head + size);
    if (!copy) return NULL;
    memcpy(copy, &file, head);
    memcpy(copy + head, data, size);
    *file_size = head + size;
    return copy;
}

// Every picture here has a job waiting for it, so a full list refuses the new one instead of dropping an old one.
int vein_hold_image(uint8_t *file, size_t size) {
    AcquireSRWLockExclusive(&g_lock);
    uint64_t all = size;
    for (size_t i = 0; i < g_count; i++) all += g_held[i].size;
    int room = g_count < WAITING && all <= kMostWaiting;
    if (room) g_held[g_count++] = (Held){ file, size };
    ReleaseSRWLockExclusive(&g_lock);
    return room;
}

static Held take_held(int newest) {
    Held h = { 0 };
    AcquireSRWLockExclusive(&g_lock);
    if (g_count) {
        size_t at = newest ? g_count - 1 : 0;
        h = g_held[at];
        memmove(g_held + at, g_held + at + 1, (--g_count - at) * sizeof *g_held);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return h;
}

#define DROP(thing) do { if (thing) IUnknown_Release((IUnknown *)(thing)); } while (0)

static IWICImagingFactory *factory(void) {
    static _Thread_local int ready;
    if (!ready) { CoInitializeEx(NULL, COINIT_MULTITHREADED); ready = 1; }
    IWICImagingFactory *f = NULL;
    return SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f)) ? f : NULL;
}

static IWICBitmapFrameDecode *frame_of(IWICImagingFactory *f, const WCHAR *path, const Held *held, UINT *w, UINT *h) {
    IWICBitmapDecoder *decoder = NULL;
    IWICStream *stream = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    if (path) IWICImagingFactory_CreateDecoderFromFilename(f, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    else if (SUCCEEDED(IWICImagingFactory_CreateStream(f, &stream)) && SUCCEEDED(IWICStream_InitializeFromMemory(stream, held->data, (DWORD)held->size)))
        IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)stream, NULL, WICDecodeMetadataCacheOnDemand, &decoder);
    if (decoder) IWICBitmapDecoder_GetFrame(decoder, 0, &frame);
    if (frame && (FAILED(IWICBitmapFrameDecode_GetSize(frame, w, h)) || !*w || !*h || (uint64_t)*w * *h > kMostPixels)) { DROP(frame); frame = NULL; }
    DROP(decoder);
    DROP(stream);
    return frame;
}

// The picture with its longer side at most `side` pixels (0 for its own size), in this order of colours. To be freed.
static uint8_t *pixels(IWICImagingFactory *f, IWICBitmapFrameDecode *frame, UINT side, REFWICPixelFormatGUID order, UINT *w, UINT *h) {
    IWICBitmapScaler *scaler = NULL;
    IWICFormatConverter *plain = NULL;
    uint8_t *out = NULL;
    UINT longer = *w > *h ? *w : *h;
    // Converted first, so that shrinking mixes colours and not places in a palette.
    BOOL ok = SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &plain))
        && SUCCEEDED(IWICFormatConverter_Initialize(plain, (IWICBitmapSource *)frame, order, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom));
    IWICBitmapSource *from = (IWICBitmapSource *)plain;
    if (ok && side && longer > side) {
        UINT nw = (UINT)((uint64_t)*w * side / longer), nh = (UINT)((uint64_t)*h * side / longer);
        *w = nw ? nw : 1;
        *h = nh ? nh : 1;
        ok = SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(f, &scaler)) && SUCCEEDED(IWICBitmapScaler_Initialize(scaler, from, *w, *h, WICBitmapInterpolationModeFant));
        from = (IWICBitmapSource *)scaler;
    }
    size_t size = (size_t)*w * *h * 4;
    if (ok && size <= 0x7fffffff && (out = (uint8_t *)malloc(size)) && FAILED(IWICBitmapSource_CopyPixels(from, NULL, *w * 4, (UINT)size, out))) { free(out); out = NULL; }
    DROP(scaler);
    DROP(plain);
    return out;
}

static int write_file(const WCHAR *path, const void *data, size_t size) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    DWORD wrote = 0;
    BOOL ok = WriteFile(file, data, (DWORD)size, &wrote, NULL) && wrote == size;
    CloseHandle(file);
    if (!ok) DeleteFileW(path);
    return ok;
}

// The picture as a PNG in memory, to be freed.
static uint8_t *png_of(IWICImagingFactory *f, IWICBitmapFrameDecode *frame, size_t *size) {
    IStream *stream = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *to = NULL;
    uint8_t *out = NULL;
    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &stream)) && SUCCEEDED(IWICImagingFactory_CreateEncoder(f, &GUID_ContainerFormatPng, NULL, &encoder))
        && SUCCEEDED(IWICBitmapEncoder_Initialize(encoder, stream, WICBitmapEncoderNoCache)) && SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(encoder, &to, NULL))
        && SUCCEEDED(IWICBitmapFrameEncode_Initialize(to, NULL)) && SUCCEEDED(IWICBitmapFrameEncode_WriteSource(to, (IWICBitmapSource *)frame, NULL))
        && SUCCEEDED(IWICBitmapFrameEncode_Commit(to)) && SUCCEEDED(IWICBitmapEncoder_Commit(encoder))) {
        STATSTG facts;
        HGLOBAL mem = NULL;
        if (SUCCEEDED(IStream_Stat(stream, &facts, STATFLAG_NONAME)) && SUCCEEDED(GetHGlobalFromStream(stream, &mem)) && facts.cbSize.QuadPart > 0) {
            *size = (size_t)facts.cbSize.QuadPart;
            const void *data = GlobalLock(mem);
            if (data && (out = (uint8_t *)malloc(*size))) memcpy(out, data, *size);
            if (data) GlobalUnlock(mem);
        }
    }
    DROP(to);
    DROP(encoder);
    DROP(stream);
    return out;
}

// Writes the picture that was read as a PNG, and one of 72 by 72 pixels for the list beside it. Returns width and height in one number, or 0.
uint64_t vein_clip_save_image(const uint8_t *s, size_t n, const uint8_t *t, size_t m) {
    Held held = take_held(!n || !m);
    WCHAR *path = held.data && n && m ? vein_utf8_to_wide(s, n) : NULL, *thumb = path ? vein_utf8_to_wide(t, m) : NULL;
    IWICImagingFactory *f = thumb ? factory() : NULL;
    UINT w = 0, h = 0;
    IWICBitmapFrameDecode *frame = f ? frame_of(f, NULL, &held, &w, &h) : NULL;
    uint64_t answer = 0;
    if (frame) {
        size_t size = held.size;
        uint8_t *made = memcmp(held.data, "\x89PNG", 4) ? png_of(f, frame, &size) : NULL;
        if ((made || !memcmp(held.data, "\x89PNG", 4)) && write_file(path, made ? made : held.data, size)) answer = (uint64_t)w << 32 | h;
        free(made);
        uint8_t *little = answer ? pixels(f, frame, SMALL, &GUID_WICPixelFormat32bppRGBA, &w, &h) : NULL;
        static const size_t row = SMALL * 4;
        uint8_t *boxed = little ? (uint8_t *)calloc(SMALL, row) : NULL;
        for (UINT y = 0; boxed && y < h; y++) memcpy(boxed + (y + (SMALL - h) / 2) * row + (SMALL - w) / 2 * 4, little + (size_t)y * w * 4, (size_t)w * 4);
        if (boxed) write_file(thumb, boxed, SMALL * row);
        free(boxed);
        free(little);
    }
    DROP(frame);
    DROP(f);
    free(thumb);
    free(path);
    free(held.data);
    return answer;
}

// The picture at a path, at most `side` pixels, as RGBA in `out`. Returns width and height in one number, or 0.
uint64_t vein_clip_picture(const uint8_t *s, size_t n, uint32_t side, uint8_t *out, size_t room) {
    WCHAR *path = out && side ? vein_utf8_to_wide(s, n) : NULL;
    IWICImagingFactory *f = path ? factory() : NULL;
    UINT w = 0, h = 0;
    IWICBitmapFrameDecode *frame = f ? frame_of(f, path, NULL, &w, &h) : NULL;
    uint8_t *all = frame ? pixels(f, frame, side, &GUID_WICPixelFormat32bppRGBA, &w, &h) : NULL;
    uint64_t answer = 0;
    if (all && (uint64_t)w * h * 4 <= room) { memcpy(out, all, (size_t)w * h * 4); answer = (uint64_t)w << 32 | h; }
    free(all);
    DROP(frame);
    DROP(f);
    free(path);
    return answer;
}

// The bytes of a file that is a PNG already, to be freed.
static uint8_t *png_file(const WCHAR *path, size_t *size) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER n = { 0 };
    uint8_t *out = GetFileSizeEx(file, &n) && n.QuadPart > 33 && n.QuadPart <= 160 * 1024 * 1024 ? (uint8_t *)malloc((size_t)n.QuadPart) : NULL;
    DWORD got = 0;
    if (out && (!ReadFile(file, out, (DWORD)n.QuadPart, &got, NULL) || got != n.QuadPart || memcmp(out, "\x89PNG\r\n\x1a\n", 8) != 0)) { free(out); out = NULL; }
    if (out) *size = got;
    CloseHandle(file);
    return out;
}

int vein_image_for_clipboard(const uint8_t *s, size_t n, uint8_t **png, size_t *png_size, uint8_t **dib, size_t *dib_size) {
    WCHAR *path = vein_utf8_to_wide(s, n);
    IWICImagingFactory *f = path ? factory() : NULL;
    UINT w = 0, h = 0;
    IWICBitmapFrameDecode *frame = f ? frame_of(f, path, NULL, &w, &h) : NULL;
    // The history has PNG files, and those are passed on as they are.
    if (frame && !(*png = png_file(path, png_size))) *png = png_of(f, frame, png_size);
    uint8_t *all = *png ? pixels(f, frame, 0, &GUID_WICPixelFormat32bppBGRA, &w, &h) : NULL;
    if (all) {
        size_t row = (size_t)w * 4;
        BITMAPV5HEADER head = { .bV5Size = sizeof head, .bV5Width = (LONG)w, .bV5Height = (LONG)h, .bV5Planes = 1, .bV5BitCount = 32, .bV5Compression = BI_BITFIELDS, .bV5SizeImage = (DWORD)(row * h),
            .bV5RedMask = 0xff0000, .bV5GreenMask = 0xff00, .bV5BlueMask = 0xff, .bV5AlphaMask = 0xff000000, .bV5CSType = LCS_sRGB, .bV5Intent = LCS_GM_IMAGES };
        *dib_size = sizeof head + row * h;
        *dib = (uint8_t *)malloc(*dib_size);
        if (*dib) {
            memcpy(*dib, &head, sizeof head);
            // The lowest row comes first.
            for (UINT y = 0; y < h; y++) memcpy(*dib + sizeof head + row * y, all + row * (h - 1 - y), row);
        }
        free(all);
    }
    DROP(frame);
    DROP(f);
    free(path);
    return *png != NULL;
}
