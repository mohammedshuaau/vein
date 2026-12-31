// The picture of an app, a file or an emoji as plain pixels. Cairo, librsvg and Pango draw it, which desktops bring for their own icons and words. They are opened when they are
// needed, so that Vein also starts where they are not.
#include "icons.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>

enum { FILE_MAX = 16 << 20, LINES_MAX = 4 << 20, PIXELS_MAX = 4096, SIDE_MAX = 1024, ARGB32 = 0, FILTER_BEST = 2 };

typedef struct _cairo Cairo;
typedef struct _cairo_surface Surface;
typedef struct _RsvgHandle Drawing;
typedef struct { double x, y, width, height; } Box;
typedef struct { int x, y, width, height; } Ink;
typedef unsigned (*Reader)(void *from, uint8_t *to, unsigned n);

static struct {
    Surface *(*image)(int kind, int w, int h);
    Surface *(*from_png)(Reader reader, void *from);
    unsigned (*state)(Surface *);
    int (*width)(Surface *);
    int (*height)(Surface *);
    int (*stride)(Surface *);
    uint8_t *(*pixels)(Surface *);
    void (*flush)(Surface *);
    void (*drop)(Surface *);
    Cairo *(*begin)(Surface *);
    void (*scale)(Cairo *, double, double);
    void (*source)(Cairo *, Surface *, double, double);
    void *(*pattern)(Cairo *);
    void (*filter)(void *, int);
    void (*extend)(void *, int);
    void (*paint)(Cairo *);
    unsigned (*trouble)(Cairo *);
    void (*end)(Cairo *);
} c;
static struct {
    Drawing *(*open)(const uint8_t *, size_t, void **);
    int (*size)(Drawing *, double *, double *);
    void (*parts)(Drawing *, int *, void *, int *, void *, int *, Box *);
    int (*draw)(Drawing *, Cairo *, const Box *, void **);
    void (*drop)(void *);
    void (*forget)(void *);
} r;
static struct {
    void *(*page)(Cairo *);
    void *(*font)(const char *);
    void (*wear)(void *, const void *);
    void (*write)(void *, const char *, int);
    int (*unknown)(void *);
    void (*measure)(void *, Ink *, Ink *);
    void (*show)(Cairo *, void *);
    void (*move)(Cairo *, double, double);
    void (*forget_font)(void *);
    void (*drop)(void *);
} w;
static int g_cairo, g_lines, g_words;

// One name that is missing makes the whole library count as missing.
static void find(void *lib, const char *name, void *to, int *all) {
    void *at = lib ? dlsym(lib, name) : NULL;
    memcpy(to, &at, sizeof at);
    if (!at) *all = 0;
}

static void open_words(void) {
    void *drawing = dlopen("libpangocairo-1.0.so.0", RTLD_NOW | RTLD_LOCAL), *words = dlopen("libpango-1.0.so.0", RTLD_NOW | RTLD_LOCAL);
    void *cairo = dlopen("libcairo.so.2", RTLD_NOW | RTLD_LOCAL), *objects = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    int all = 1;
    find(drawing, "pango_cairo_create_layout", &w.page, &all);
    find(drawing, "pango_cairo_show_layout", &w.show, &all);
    find(words, "pango_font_description_from_string", &w.font, &all);
    find(words, "pango_font_description_free", &w.forget_font, &all);
    find(words, "pango_layout_set_font_description", &w.wear, &all);
    find(words, "pango_layout_set_text", &w.write, &all);
    find(words, "pango_layout_get_unknown_glyphs_count", &w.unknown, &all);
    find(words, "pango_layout_get_pixel_extents", &w.measure, &all);
    find(cairo, "cairo_move_to", &w.move, &all);
    find(objects, "g_object_unref", &w.drop, &all);
    g_words = all;
}

static void open_libraries(void) {
    void *lib = dlopen("libcairo.so.2", RTLD_NOW | RTLD_LOCAL);
    int all = lib != NULL;
    find(lib, "cairo_image_surface_create", &c.image, &all);
    find(lib, "cairo_image_surface_create_from_png_stream", &c.from_png, &all);
    find(lib, "cairo_surface_status", &c.state, &all);
    find(lib, "cairo_image_surface_get_width", &c.width, &all);
    find(lib, "cairo_image_surface_get_height", &c.height, &all);
    find(lib, "cairo_image_surface_get_stride", &c.stride, &all);
    find(lib, "cairo_image_surface_get_data", &c.pixels, &all);
    find(lib, "cairo_surface_flush", &c.flush, &all);
    find(lib, "cairo_surface_destroy", &c.drop, &all);
    find(lib, "cairo_create", &c.begin, &all);
    find(lib, "cairo_scale", &c.scale, &all);
    find(lib, "cairo_set_source_surface", &c.source, &all);
    find(lib, "cairo_get_source", &c.pattern, &all);
    find(lib, "cairo_pattern_set_filter", &c.filter, &all);
    find(lib, "cairo_pattern_set_extend", &c.extend, &all);
    find(lib, "cairo_paint", &c.paint, &all);
    find(lib, "cairo_status", &c.trouble, &all);
    find(lib, "cairo_destroy", &c.end, &all);
    g_cairo = all;
    if (all) open_words();
    lib = all ? dlopen("librsvg-2.so.2", RTLD_NOW | RTLD_LOCAL) : NULL;
    if (!lib) return;
    void *objects = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_LOCAL), *basics = dlopen("libglib-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    find(lib, "rsvg_handle_new_from_data", &r.open, &all);
    find(lib, "rsvg_handle_get_intrinsic_dimensions", &r.parts, &all);
    find(lib, "rsvg_handle_render_document", &r.draw, &all);
    find(objects, "g_object_unref", &r.drop, &all);
    find(basics, "g_error_free", &r.forget, &all);
    g_lines = all;
    // Since 2.52. Without it the drawing's own box says how wide it is.
    find(lib, "rsvg_handle_get_intrinsic_size_in_pixels", &r.size, &all);
}

typedef struct { const uint8_t *data; size_t at, len; } Bytes;

static unsigned next_bytes(void *from, uint8_t *to, unsigned n) {
    Bytes *b = from;
    // What Cairo calls a failed read.
    if (b->len - b->at < n) return 10;
    memcpy(to, b->data + b->at, n);
    b->at += n;
    return 0;
}

static uint32_t big(const uint8_t *d) { return (uint32_t)d[0] << 24 | (uint32_t)d[1] << 16 | (uint32_t)d[2] << 8 | d[3]; }

// The size that a picture gets in a square. It never grows here: whoever shows it does that better than a file that was made larger.
static void fit(double w, double h, int side, int grows, int *to_w, int *to_h) {
    double most = w > h ? w : h, by = grows || most > side ? side / most : 1;
    *to_w = (int)(w * by + 0.5);
    *to_h = (int)(h * by + 0.5);
    if (*to_w < 1) *to_w = 1;
    if (*to_h < 1) *to_h = 1;
}

static Surface *draw_png(const uint8_t *data, size_t len, int side) {
    // What it says about itself is looked at before anything is made of it.
    if (len < 33 || memcmp(data + 12, "IHDR", 4) != 0) return NULL;
    uint32_t w = big(data + 16), h = big(data + 20);
    if (w == 0 || h == 0 || w > PIXELS_MAX || h > PIXELS_MAX) return NULL;
    Bytes from = { data, 0, len };
    Surface *whole = c.from_png(next_bytes, &from), *out = NULL;
    int to_w, to_h;
    fit(w, h, side, 0, &to_w, &to_h);
    if (c.state(whole) == 0 && c.width(whole) == (int)w && c.height(whole) == (int)h) {
        out = c.image(ARGB32, to_w, to_h);
        Cairo *pen = c.begin(out);
        c.scale(pen, (double)to_w / w, (double)to_h / h);
        c.source(pen, whole, 0, 0);
        c.filter(c.pattern(pen), FILTER_BEST);
        // The edge is not mixed with nothing.
        c.extend(c.pattern(pen), 3);
        c.paint(pen);
        if (c.trouble(pen) != 0) { c.drop(out); out = NULL; }
        c.end(pen);
    }
    c.drop(whole);
    return out;
}

static Surface *draw_lines(const uint8_t *data, size_t len, int side) {
    if (!g_lines || len > LINES_MAX) return NULL;
    // It gets no name of a file, so it can fetch no other one.
    void *why = NULL;
    Drawing *drawing = r.open(data, len, &why);
    if (why) r.forget(why);
    if (!drawing) return NULL;
    double w = 0, h = 0;
    if (!r.size || !r.size(drawing, &w, &h)) {
        int has_w = 0, has_h = 0, has_box = 0;
        double lengths[2][2] = { { 0 } };
        Box box = { 0 };
        r.parts(drawing, &has_w, lengths[0], &has_h, lengths[1], &has_box, &box);
        w = has_box ? box.width : 1;
        h = has_box ? box.height : 1;
    }
    Surface *out = NULL;
    // Also refuses what is no number.
    if (w > 0 && h > 0 && w < 1e6 && h < 1e6) {
        int to_w, to_h;
        fit(w, h, side, 1, &to_w, &to_h);
        out = c.image(ARGB32, to_w, to_h);
        Cairo *pen = c.begin(out);
        Box all = { 0, 0, to_w, to_h };
        why = NULL;
        int done = r.draw(drawing, pen, &all, &why);
        if (why) r.forget(why);
        if (!done || c.trouble(pen) != 0) { c.drop(out); out = NULL; }
        c.end(pen);
    }
    r.drop(drawing);
    return out;
}

// Cairo keeps colours multiplied with how solid they are, in the order of the machine. Vein takes them plain.
static uint64_t hand_over(Surface *s, uint8_t *out, size_t room) {
    c.flush(s);
    int w = c.width(s), h = c.height(s), stride = c.stride(s);
    const uint8_t *from = c.pixels(s);
    if (!from || room < (size_t)w * (size_t)h * 4) return 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++, out += 4) {
            uint32_t one;
            memcpy(&one, from + (size_t)y * (size_t)stride + (size_t)x * 4, 4);
            uint32_t solid = one >> 24;
            for (int i = 0; i < 3; i++) {
                uint32_t part = (one >> (16 - 8 * i)) & 255, plain = solid ? (part * 255 + solid / 2) / solid : 0;
                out[i] = (uint8_t)(plain > 255 ? 255 : plain);
            }
            out[3] = (uint8_t)solid;
        }
    }
    return (uint64_t)w << 32 | (uint32_t)h;
}

// A font without colours, or one that only has a box for it, is no picture of it.
static int is_coloured(Surface *s) {
    c.flush(s);
    int many = 0;
    for (int y = 0; y < c.height(s); y++) for (int x = 0; x < c.width(s); x++) {
        const uint8_t *p = c.pixels(s) + (size_t)y * (size_t)c.stride(s) + (size_t)x * 4;
        int d = abs(p[0] - p[1]) + abs(p[1] - p[2]);
        if (d > 24 && ++many > 8) return 1;
    }
    return 0;
}

static Surface *draw_emoji(const char *text, int side) {
    if (!g_words) return NULL;
    Surface *out = c.image(ARGB32, side, side);
    Cairo *pen = c.begin(out);
    void *page = w.page(pen), *font = w.font("Noto Color Emoji 96");
    w.wear(page, font);
    w.write(page, text, -1);
    Ink ink = { 0 };
    w.measure(page, &ink, NULL);
    int most = ink.width > ink.height ? ink.width : ink.height, good = most > 0 && most < 4096 && w.unknown(page) == 0;
    if (good) {
        double by = (double)side / most;
        c.scale(pen, by, by);
        w.move(pen, (most - ink.width) / 2.0 - ink.x, (most - ink.height) / 2.0 - ink.y);
        w.show(pen, page);
        good = c.trouble(pen) == 0;
    }
    w.forget_font(font);
    w.drop(page);
    c.end(pen);
    if (good && is_coloured(out)) return out;
    c.drop(out);
    return NULL;
}

uint64_t vein_app_picture(const uint8_t *target, size_t n, uint32_t side, uint8_t *out, size_t room) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    char path[4096], icon[4096];
    if (!target || !out || side == 0 || n < 5 || n >= sizeof path || memchr(target, 0, n)) return 0;
    if (side > SIDE_MAX) side = SIDE_MAX;
    memcpy(path, target, n);
    path[n] = 0;
    pthread_once(&once, open_libraries);
    if (!g_cairo) return 0;
    if (!strncmp(path, "emoji:", 6)) {
        Surface *drawn = n <= 70 ? draw_emoji(path + 6, (int)side) : NULL;
        uint64_t told = drawn ? hand_over(drawn, out, room) : 0;
        if (drawn) c.drop(drawn);
        return told;
    }
    if (path[0] != '/') return 0;
    if (n > 8 && !strcmp(path + n - 8, ".desktop")) {
        if (!vein_icon_file(path, (int)side, icon, sizeof icon)) return 0;
        strcpy(path, icon);
    }
    size_t len = 0;
    uint8_t *data = (uint8_t *)vein_read_file(path, FILE_MAX, &len);
    if (!data) return 0;
    const char *end = strrchr(path, '.');
    Surface *s = NULL;
    // What is in it counts, not its name. A drawing has no mark at its beginning, so for one the name has to fit too.
    if (len > 8 && memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0) s = draw_png(data, len, (int)side);
    else if (end && !strcmp(end, ".svg")) s = draw_lines(data, len, (int)side);
    uint64_t size = s && c.state(s) == 0 ? hand_over(s, out, room) : 0;
    if (s) c.drop(s);
    free(data);
    return size;
}
