/*
 * canvas.c - implementation of canvas.h using SDL2.
 *
 * You do not need to read this file to use the library, but you may.
 *
 * How it works:
 *   - The window lives in its own thread. That thread draws the picture,
 *     answers the mouse and keyboard, and keeps the window alive about 100
 *     times a second, whatever your program is doing: waiting in scanf(),
 *     running a long loop, or in the middle of a recursion. Every function
 *     below is called from YOUR thread and only records what you asked for,
 *     under a lock (an SDL mutex) that the window thread also takes.
 *   - Everything you draw is RECORDED in a list (a "display list"), as exact
 *     double coordinates, with its colour. Filled shapes are recorded as
 *     triangles and pictures as a reference to a loaded image.
 *   - The window shows a COPY of that list, taken when you call
 *     canvas_show(), or by itself every AUTO_SHOW_MS if you don't. That copy
 *     is what makes animation smooth: a game that clears and redraws the
 *     whole frame is never caught half-drawn.
 *   - What you see is a picture of the copy through a "view": a zoom factor
 *     and the canvas point at the window's top-left corner. The picture is
 *     kept in an off-screen image (a texture); new lines are simply added to
 *     it, and only a zoom, a pan or a new frame redraws all of it.
 *   - Under everything is an optional "pixel layer": a window-sized image
 *     you set and read one pixel at a time. It only exists once you use it.
 *   - canvas_console() swaps the program's standard output and input for
 *     pipes (POSIX pipe() and dup2()). The window thread reads what printf()
 *     writes and shows it, and sends what you type in the window to scanf().
 *   - Zoom, pan and pause only work after canvas_view_controls(1). Until
 *     then the keyboard belongs to your program.
 */
#define _POSIX_C_SOURCE 200809L   /* setenv, pipe, dup2, fcntl */

#include "canvas.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>       /* PNG and JPG: link with -lSDL2_image */
#include <ctype.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MIN_ZOOM      0.1
#define MAX_ZOOM      5000.0
#define TICK_MS       8           /* the window thread wakes this often */
#define AUTO_SHOW_MS  50          /* show new drawing at least this often */

/* ------------------------------------------------------------------ */
/* State                                                               */
/* ------------------------------------------------------------------ */

/* One recorded drawing operation. */
enum { PRIM_LINE, PRIM_POINT, PRIM_TRIANGLE, PRIM_IMAGE };
typedef struct {
    double x1, y1, x2, y2, x3, y3;  /* canvas units. Images: x1,y1 is the
                                       top-left corner, x2,y2 the size. */
    Uint8 r, g, b, a;
    Uint8 kind;
    int   image;                    /* PRIM_IMAGE: index into images[] */
} Prim;

typedef struct {
    Prim  *items;
    size_t n, cap;
} PrimList;

/* Pictures loaded from files. The file is read (into `surface`) by your
 * thread; the window thread turns it into a texture the first time it is
 * drawn. Kept, so a sprite drawn every frame is read from disk only once. */
#define MAX_IMAGES 64
typedef struct {
    char         name[256];
    SDL_Surface *surface;           /* NULL if the file couldn't be read */
    SDL_Texture *tex;
} Image;

static SDL_mutex  *lock = NULL;     /* guards everything shared below */
static SDL_cond   *wake = NULL;     /* start-up and save requests */
static SDL_Thread *thread = NULL;

/* Owned by the window thread. */
static SDL_Window   *window   = NULL;
static SDL_Renderer *renderer = NULL;
static SDL_Texture  *cache    = NULL;   /* the picture of `shown`, current view */
static SDL_Texture  *pixel_tex = NULL;
static size_t ncached = 0;              /* how much of `shown` is in the cache */
static int    cache_ok = 0;             /* 0 = redraw the cache from scratch */

/* Shared (take `lock`). */
static PrimList live;                   /* what your program is drawing */
static PrimList shown;                  /* the copy the window shows */
static unsigned live_gen = 0;           /* +1 at every canvas_clear() */
static unsigned shown_gen = 0;          /* live_gen when `shown` was copied */
static int    live_changed = 0;         /* drawing not yet shown */
static Uint32 last_show = 0;
static int    need_present = 0;         /* put the picture on screen again */

static Image  images[MAX_IMAGES];
static int    nimages = 0;

static Uint32 *pixels = NULL;           /* the pixel layer, ARGB */
static int    pixels_used = 0, pixels_dirty = 0;

static int    win_w, win_h;
static char   base_title[200];
static Uint8  bg_r = 18, bg_g = 18, bg_b = 24;          /* live background */
static Uint8  shown_bg_r = 18, shown_bg_g = 18, shown_bg_b = 24;

static double zoom = 1.0;               /* 1.0 = one canvas unit per pixel */
static double view_x = 0, view_y = 0;   /* canvas point at the window's top-left */
static int    dragging = 0;
static int    view_controls = 0;        /* zoom/pan/pause: off until asked for */
static int    reset_view_wanted = 0;
static int    paused = 0;

static int    marker_on = 0;
static double marker_x, marker_y;

static Uint8  key_state[SDL_NUM_SCANCODES];  /* 1 while held */
static Uint8  presses[SDL_NUM_SCANCODES];    /* presses not yet collected */
static Uint8  clicks[8];                     /* clicks not yet collected */
static int    mouse_sx = 0, mouse_sy = 0;    /* screen pixels */
static Uint32 mouse_buttons = 0;

static int    is_open = 0;              /* canvas_open() succeeded */
static int    closed = 0;               /* the window was closed (or ESC) */
static int    start_result = 0;         /* 1 starting, 0 ok, -1 failed */
static int    quit_wanted = 0;

static char   save_name[512];
static int    save_wanted = 0, save_result = 0;

/* Used only by your thread. */
static Uint8  cur_r = 255, cur_g = 255, cur_b = 255, cur_a = 255;
static double dash_size = 0, dash_left = 0;
static int    dash_on = 1;
static Uint32 open_ticks = 0;
static int    exit_hook = 0;

/* The console (canvas_console). */
#define CON_KEEP   400                  /* lines of output kept */
#define CON_COLS   200                  /* longest line kept */
#define CON_SIZE   12.0                 /* text size in pixels */
static int    con_lines = 0;            /* lines shown; 0 = no console */
static int    con_text_on = 0;          /* window thread: text input started */
static char   con[CON_KEEP][CON_COLS + 1];
static int    con_last = 0;             /* index of the line being written */
static int    con_count = 1;            /* lines in use (at least the last) */
static char   con_edit[CON_COLS + 1];   /* what is being typed */
static int    con_edit_len = 0;
static int    con_out = -1;             /* read end of the stdout pipe */
static int    con_in = -1;              /* write end of the stdin pipe */
static int    saved_stdout = -1, saved_stdin = -1;
static int    con_eof_sent = 0;

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

static Uint8 clamp255(int v)
{
    return (Uint8)(v < 0 ? 0 : v > 255 ? 255 : v);
}

static float to_screen_x(double x) { return (float)((x - view_x) * zoom); }
static float to_screen_y(double y) { return (float)((y - view_y) * zoom); }

/* Room for one more item; NULL if out of memory. */
static Prim *list_add(PrimList *l)
{
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 4096;
        Prim *p = realloc(l->items, cap * sizeof *p);
        if (!p) { return NULL; }
        l->items = p;
        l->cap = cap;
    }
    return &l->items[l->n++];
}

/* Copy `count` items onto the end of l. */
static int list_append(PrimList *l, const Prim *from, size_t count)
{
    if (count == 0) { return 0; }
    if (l->n + count > l->cap) {
        size_t cap = l->cap ? l->cap : 4096;
        while (cap < l->n + count) { cap *= 2; }
        Prim *p = realloc(l->items, cap * sizeof *p);
        if (!p) { return -1; }
        l->items = p;
        l->cap = cap;
    }
    memcpy(l->items + l->n, from, count * sizeof *from);
    l->n += count;
    return 0;
}

/* Make what has been drawn so far the picture the window shows. Called
 * with the lock held. Only the new part is copied when the program has
 * just added to the picture; after a canvas_clear() all of it is. */
static void show_locked(void)
{
    if (!live_changed) { return; }
    if (shown_gen == live_gen && shown.n <= live.n) {
        list_append(&shown, live.items + shown.n, live.n - shown.n);
    } else {
        shown.n = 0;
        list_append(&shown, live.items, live.n);
        shown_gen = live_gen;
        cache_ok = 0;
    }
    shown_bg_r = bg_r; shown_bg_g = bg_g; shown_bg_b = bg_b;
    live_changed = 0;
    last_show = SDL_GetTicks();
    need_present = 1;
}

/* Add one operation to the live list in the current colour. Lock held. */
static Prim *new_prim_locked(int kind)
{
    Prim *p = list_add(&live);
    if (!p) {
        fprintf(stderr, "canvas: out of memory, drawing stopped\n");
        return NULL;
    }
    memset(p, 0, sizeof *p);
    p->r = cur_r; p->g = cur_g; p->b = cur_b; p->a = cur_a;
    p->kind = (Uint8)kind;
    live_changed = 1;
    return p;
}

static void record(double x1, double y1, double x2, double y2, int is_point)
{
    if (!is_open) { return; }
    SDL_LockMutex(lock);
    Prim *p = new_prim_locked(is_point ? PRIM_POINT : PRIM_LINE);
    if (p) {
        p->x1 = x1; p->y1 = y1;
        p->x2 = x2; p->y2 = y2;
    }
    SDL_UnlockMutex(lock);
}

static void record_triangle(double x1, double y1, double x2, double y2,
                            double x3, double y3)
{
    if (!is_open) { return; }
    SDL_LockMutex(lock);
    Prim *p = new_prim_locked(PRIM_TRIANGLE);
    if (p) {
        p->x1 = x1; p->y1 = y1;
        p->x2 = x2; p->y2 = y2;
        p->x3 = x3; p->y3 = y3;
    }
    SDL_UnlockMutex(lock);
}

/* ------------------------------------------------------------------ */
/* The stroke font                                                     */
/* ------------------------------------------------------------------ */

/* Each glyph is one or more strokes separated by spaces. A stroke is a run
 * of points, two digits each ("x then y" on a grid 4 wide; capitals are
 * 6 tall, lowercase letters sit from 2 to 6, and tails go down to 8),
 * joined by straight lines. "0040 2026" is T: a bar along the top, then a
 * stem. */
static const char *const glyphs[128] = {
    ['A'] = "0602204246 0343",
    ['B'] = "06003041423303 3344453606",
    ['C'] = "4130100105163645",
    ['D'] = "00304145360600",
    ['E'] = "40000646 0333",
    ['F'] = "400006 0333",
    ['G'] = "41301001051636454323",
    ['H'] = "0006 4046 0343",
    ['I'] = "1030 2026 1636",
    ['J'] = "4045361605",
    ['K'] = "0006 400346",
    ['L'] = "000646",
    ['M'] = "0600234046",
    ['N'] = "06004640",
    ['O'] = "103041453616050110",
    ['P'] = "06003041423303",
    ['Q'] = "103041453616050110 2446",
    ['R'] = "06003041423303 2346",
    ['S'] = "413010010213334445361605",
    ['T'] = "0040 2026",
    ['U'] = "000516364540",
    ['V'] = "002640",
    ['W'] = "0016233640",
    ['X'] = "0046 4006",
    ['Y'] = "002340 2326",
    ['Z'] = "00400646",
    ['a'] = "4246 4332120305163645",
    ['b'] = "0006 0312324345361605",
    ['c'] = "4332120305163645",
    ['d'] = "4046 4332120305163645",
    ['e'] = "04444332120305163645",
    ['f'] = "30201116 0232",
    ['g'] = "4332120304153544 4247381807",
    ['h'] = "0006 0312324346",
    ['i'] = "2226 2021",
    ['j'] = "3237281807 3031",
    ['k'] = "0006 320446",
    ['l'] = "10152636",
    ['m'] = "0602 03122326 23324346",
    ['n'] = "0602 0312324346",
    ['o'] = "123243453616050312",
    ['p'] = "0802 0312324345361605",
    ['q'] = "4842 4332120305163645",
    ['r'] = "0602 042242",
    ['s'] = "43321203143445361605",
    ['t'] = "10152636 0232",
    ['u'] = "0205163645 4246",
    ['v'] = "022642",
    ['w'] = "0216233642",
    ['x'] = "0246 4206",
    ['y'] = "0226 4218",
    ['z'] = "02420646",
    ['0'] = "103041453616050110 0541",
    ['1'] = "112026 1636",
    ['2'] = "01103041420646",
    ['3'] = "0110304142334445361605 1333",
    ['4'] = "36300444",
    ['5'] = "4000033344453606",
    ['6'] = "30100105163645443303",
    ['7'] = "004016",
    ['8'] = "13020110304142331304051636454433",
    ['9'] = "43130201103041453616",
    ['.'] = "2526",
    [','] = "2517",
    [':'] = "2122 2526",
    [';'] = "2122 2517",
    ['!'] = "2024 2526",
    ['?'] = "01103041422324 2526",
    ['-'] = "0343",
    ['+'] = "0343 2125",
    ['='] = "0242 0444",
    ['/'] = "0640",
    ['\\'] = "0046",
    ['('] = "30121436",
    [')'] = "10323416",
    ['['] = "30101636",
    [']'] = "10303616",
    ['{'] = "302011120314152636",
    ['}'] = "102031324334352616",
    ['<'] = "400346",
    ['>'] = "004306",
    ['_'] = "0646",
    ['|'] = "2026",
    ['^'] = "122032",
    ['~'] = "03123443",
    ['`'] = "1021",
    ['\''] = "2021",
    ['"'] = "1011 3031",
    ['*'] = "1135 3115 0343",
    ['#'] = "1016 3036 0242 0444",
    ['%'] = "0640 0010110100 3545463635",
    ['$'] = "413010010213334445361605 2027",
    ['&'] = "4613112031320405162644",
    ['@'] = "4541301001051646 343222132434",
};

#define GLYPH_ADVANCE 6.0   /* 4 for the letter, 2 for the gap after it */
#define LINE_ADVANCE  10.0  /* letter, tails, and a little space */

/* Something that draws one line: canvas_text() records it in the display
 * list; the console draws straight onto the screen. */
typedef void (*line_fn)(double x1, double y1, double x2, double y2);

static void stroke_text(double x, double y, double size, const char *text, line_fn line)
{
    double s = size / 6.0;               /* a capital is 6 grid units tall */
    double pen_x = x, pen_y = y;
    for (const char *c = text; *c; c++) {
        int ch = (unsigned char)*c;
        if (ch == '\n') {
            pen_x = x;
            pen_y += LINE_ADVANCE * s;
            continue;
        }
        const char *g = ch < 128 ? glyphs[ch] : NULL;
        if (!g && ch >= 'a' && ch <= 'z') { g = glyphs[ch - 'a' + 'A']; }
        if (g) {
            double px = 0, py = 0;
            int have_prev = 0;
            for (const char *q = g; *q; ) {
                if (*q == ' ') { have_prev = 0; q++; continue; }
                if (!q[1]) { break; }
                double gx = pen_x + (q[0] - '0') * s;
                double gy = pen_y + (q[1] - '0') * s;
                if (have_prev) { line(px, py, gx, gy); }
                px = gx; py = gy; have_prev = 1;
                q += 2;
            }
        }
        pen_x += GLYPH_ADVANCE * s;
    }
}

static void record_line(double x1, double y1, double x2, double y2)
{
    record(x1, y1, x2, y2, 0);
}

/* ------------------------------------------------------------------ */
/* The window thread: drawing the picture                              */
/* ------------------------------------------------------------------ */

/* Trim the line (x1,y1)-(x2,y2) to the window plus a small margin
 * (Liang-Barsky clipping). Returns 0 if none of it is visible. When zoomed
 * far in, lines can be millions of pixels long. */
static int clip_line(double *x1, double *y1, double *x2, double *y2)
{
    const double lo_x = -2, lo_y = -2, hi_x = win_w + 2, hi_y = win_h + 2;
    double dx = *x2 - *x1, dy = *y2 - *y1;
    double p[4] = { -dx, dx, -dy, dy };
    double q[4] = { *x1 - lo_x, hi_x - *x1, *y1 - lo_y, hi_y - *y1 };
    double t0 = 0, t1 = 1;

    for (int i = 0; i < 4; i++) {
        if (p[i] == 0) {
            if (q[i] < 0) { return 0; }
        } else {
            double t = q[i] / p[i];
            if (p[i] < 0) { if (t > t1) { return 0; } if (t > t0) { t0 = t; } }
            else          { if (t < t0) { return 0; } if (t < t1) { t1 = t; } }
        }
    }
    double ox = *x1, oy = *y1;
    *x1 = ox + t0 * dx;  *y1 = oy + t0 * dy;
    *x2 = ox + t1 * dx;  *y2 = oy + t1 * dy;
    return 1;
}

static int on_screen(double left, double top, double right, double bottom)
{
    return right >= -2 && bottom >= -2 && left <= win_w + 2 && top <= win_h + 2;
}

static void draw_prims(const Prim *list, size_t from, size_t to)
{
    for (size_t i = from; i < to; i++) {
        const Prim *p = &list[i];
        SDL_SetRenderDrawColor(renderer, p->r, p->g, p->b, p->a);
        if (p->kind == PRIM_TRIANGLE) {
            SDL_Vertex v[3];
            double xs[3] = { p->x1, p->x2, p->x3 }, ys[3] = { p->y1, p->y2, p->y3 };
            double lo_x = 1e300, lo_y = 1e300, hi_x = -1e300, hi_y = -1e300;
            for (int k = 0; k < 3; k++) {
                v[k].position.x = to_screen_x(xs[k]);
                v[k].position.y = to_screen_y(ys[k]);
                v[k].color.r = p->r; v[k].color.g = p->g;
                v[k].color.b = p->b; v[k].color.a = p->a;
                v[k].tex_coord.x = v[k].tex_coord.y = 0;
                if (v[k].position.x < lo_x) { lo_x = v[k].position.x; }
                if (v[k].position.x > hi_x) { hi_x = v[k].position.x; }
                if (v[k].position.y < lo_y) { lo_y = v[k].position.y; }
                if (v[k].position.y > hi_y) { hi_y = v[k].position.y; }
            }
            if (on_screen(lo_x, lo_y, hi_x, hi_y)) {
                SDL_RenderGeometry(renderer, NULL, v, 3, NULL, 0);
            }
        } else if (p->kind == PRIM_IMAGE) {
            Image *im = &images[p->image];
            if (!im->tex && im->surface) {
                im->tex = SDL_CreateTextureFromSurface(renderer, im->surface);
                if (im->tex) { SDL_SetTextureBlendMode(im->tex, SDL_BLENDMODE_BLEND); }
            }
            SDL_FRect dst = { to_screen_x(p->x1), to_screen_y(p->y1),
                              (float)(p->x2 * zoom), (float)(p->y2 * zoom) };
            if (im->tex && on_screen(dst.x, dst.y, dst.x + dst.w, dst.y + dst.h)) {
                SDL_SetTextureAlphaMod(im->tex, p->a);
                SDL_RenderCopyF(renderer, im->tex, NULL, &dst);
            }
        } else if (p->kind == PRIM_POINT) {
            float x = to_screen_x(p->x1), y = to_screen_y(p->y1);
            if (x < -2 || y < -2 || x > win_w + 2 || y > win_h + 2) { continue; }
            if (zoom <= 1.5) {
                SDL_RenderDrawPointF(renderer, x, y);
            } else {                 /* a point has no size: keep it a small dot */
                SDL_FRect dot = { x - 1, y - 1, 3, 3 };
                SDL_RenderFillRectF(renderer, &dot);
            }
        } else {
            double x1 = (p->x1 - view_x) * zoom, y1 = (p->y1 - view_y) * zoom;
            double x2 = (p->x2 - view_x) * zoom, y2 = (p->y2 - view_y) * zoom;
            if (clip_line(&x1, &y1, &x2, &y2)) {
                SDL_RenderDrawLineF(renderer, (float)x1, (float)y1, (float)x2, (float)y2);
            }
        }
    }
}

static void screen_line(double x1, double y1, double x2, double y2)
{
    SDL_RenderDrawLineF(renderer, (float)x1, (float)y1, (float)x2, (float)y2);
}

/* The console: a dark band along the bottom with the last few lines of
 * output, then what is being typed and a cursor. */
static void draw_console(void)
{
    double line_h = LINE_ADVANCE * CON_SIZE / 6.0;
    double top = win_h - con_lines * line_h - 8;
    SDL_FRect band = { 0, (float)top, (float)win_w, (float)(win_h - top) };
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 200);
    SDL_RenderFillRectF(renderer, &band);
    SDL_SetRenderDrawColor(renderer, 120, 120, 120, 255);
    SDL_RenderDrawLineF(renderer, 0, (float)top, (float)win_w, (float)top);

    int first = con_count > con_lines ? con_count - con_lines : 0;
    SDL_SetRenderDrawColor(renderer, 220, 230, 220, 255);
    for (int k = first; k < con_count; k++) {
        int idx = (con_last - (con_count - 1 - k) + CON_KEEP) % CON_KEEP;
        double y = top + 4 + (k - first) * line_h;
        stroke_text(6, y, CON_SIZE, con[idx], screen_line);
        if (k == con_count - 1) {                 /* the line being typed on */
            double x = 6 + strlen(con[idx]) * GLYPH_ADVANCE * CON_SIZE / 6.0;
            SDL_SetRenderDrawColor(renderer, 255, 230, 120, 255);
            stroke_text(x, y, CON_SIZE, con_edit, screen_line);
            if ((SDL_GetTicks() / 500) % 2 == 0) {
                double cx = x + con_edit_len * GLYPH_ADVANCE * CON_SIZE / 6.0;
                SDL_RenderDrawLineF(renderer, (float)cx, (float)(y + CON_SIZE),
                                    (float)(cx + 8), (float)(y + CON_SIZE));
            }
        }
    }
}

/* Bring the cached picture up to date and put it on screen. Lock held. */
static void present(void)
{
    SDL_SetRenderTarget(renderer, cache);
    if (pixels_dirty) { cache_ok = 0; }          /* the layer under everything changed */
    if (!cache_ok) {
        SDL_SetRenderDrawColor(renderer, shown_bg_r, shown_bg_g, shown_bg_b, 255);
        SDL_RenderClear(renderer);
        if (pixels_used) {
            if (!pixel_tex) {
                pixel_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                              SDL_TEXTUREACCESS_STREAMING, win_w, win_h);
                if (pixel_tex) { SDL_SetTextureBlendMode(pixel_tex, SDL_BLENDMODE_BLEND); }
            }
            if (pixel_tex) {
                SDL_UpdateTexture(pixel_tex, NULL, pixels, win_w * (int)sizeof *pixels);
                SDL_FRect dst = { to_screen_x(0), to_screen_y(0),
                                  (float)(win_w * zoom), (float)(win_h * zoom) };
                SDL_RenderCopyF(renderer, pixel_tex, NULL, &dst);
            }
        }
        pixels_dirty = 0;
        ncached = 0;
        cache_ok = 1;
    }
    draw_prims(shown.items, ncached, shown.n);
    ncached = shown.n;

    SDL_SetRenderTarget(renderer, NULL);
    SDL_RenderCopy(renderer, cache, NULL, NULL);
    if (marker_on) {                         /* drawn on top, never cached */
        float x = to_screen_x(marker_x), y = to_screen_y(marker_y);
        SDL_SetRenderDrawColor(renderer, 90, 255, 130, 255);
        SDL_RenderDrawLineF(renderer, x - 10, y, x + 10, y);
        SDL_RenderDrawLineF(renderer, x, y - 10, x, y + 10);
        SDL_FRect box = { x - 5, y - 5, 10, 10 };
        SDL_RenderDrawRectF(renderer, &box);
    }
    if (con_lines > 0) { draw_console(); }
    SDL_RenderPresent(renderer);
    need_present = 0;
}

/* ------------------------------------------------------------------ */
/* The window thread: the view, the keyboard and the mouse             */
/* ------------------------------------------------------------------ */

static void update_title(void)
{
    char title[256];
    if (fabs(zoom - 1.0) < 1e-9 && view_x == 0 && view_y == 0) {
        snprintf(title, sizeof title, "%s", base_title);
    } else {
        snprintf(title, sizeof title, "%s  [%.0f%%]  (0 = reset view)",
                 base_title, zoom * 100);
    }
    SDL_SetWindowTitle(window, title);
}

static void view_changed(void)
{
    cache_ok = 0;
    need_present = 1;
    update_title();
}

static void zoom_at(double factor, double sx, double sy)
{
    double new_zoom = zoom * factor;
    if (new_zoom < MIN_ZOOM) { new_zoom = MIN_ZOOM; }
    if (new_zoom > MAX_ZOOM) { new_zoom = MAX_ZOOM; }
    double cx = view_x + sx / zoom;          /* canvas point under the mouse */
    double cy = view_y + sy / zoom;
    zoom = new_zoom;
    view_x = cx - sx / zoom;
    view_y = cy - sy / zoom;
    view_changed();
}

static void reset_view(void)
{
    zoom = 1.0;
    view_x = view_y = 0;
    view_changed();
}

/* --- the console's two pipes (window thread side) --- */

static void con_newline(void)
{
    con_last = (con_last + 1) % CON_KEEP;
    con[con_last][0] = '\0';
    if (con_count < CON_KEEP) { con_count++; }
}

static void con_add_char(char ch)
{
    int cols = (int)((win_w - 12) / (GLYPH_ADVANCE * CON_SIZE / 6.0));
    if (cols > CON_COLS) { cols = CON_COLS; }
    if (ch == '\n') { con_newline(); return; }
    if (ch == '\r') { return; }
    if (ch == '\t') {
        do { con_add_char(' '); } while (strlen(con[con_last]) % 4 != 0);
        return;
    }
    if ((unsigned char)ch < 32) { return; }
    size_t len = strlen(con[con_last]);
    if ((int)len >= cols) { con_newline(); len = 0; }
    con[con_last][len] = ch;
    con[con_last][len + 1] = '\0';
}

/* Show what printf() wrote, and pass it on to the terminal as well. */
static void con_read_output(void)
{
    char buf[4096];
    ssize_t n;
    while (con_out >= 0 && (n = read(con_out, buf, sizeof buf)) > 0) {
        if (saved_stdout >= 0 && write(saved_stdout, buf, (size_t)n) < 0) {
            /* the terminal is gone: the window still shows it */
        }
        for (ssize_t i = 0; i < n; i++) { con_add_char(buf[i]); }
        need_present = 1;
    }
}

/* Enter: the typed line goes to scanf(), and stays on screen. */
static void con_send_line(void)
{
    for (int i = 0; i < con_edit_len; i++) { con_add_char(con_edit[i]); }
    con_add_char('\n');
    if (con_in >= 0) {
        con_edit[con_edit_len] = '\n';
        if (write(con_in, con_edit, (size_t)con_edit_len + 1) < 0) {
            /* the program closed its input */
        }
    }
    if (saved_stdout >= 0) {                     /* the terminal keeps a record */
        if (write(saved_stdout, con_edit, (size_t)con_edit_len + 1) < 0) {
            /* ignore */
        }
    }
    con_edit_len = 0;
    con_edit[0] = '\0';
    need_present = 1;
}

/* No more input: scanf() and getchar() get EOF. */
static void con_send_eof(void)
{
    if (con_in >= 0 && !con_eof_sent) {
        close(con_in);
        con_in = -1;
        con_eof_sent = 1;
    }
}

static void handle_event(const SDL_Event *e)
{
    if (e->type == SDL_QUIT
            || (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_ESCAPE)) {
        if (!closed) {
            closed = 1;
            SDL_HideWindow(window);
            con_send_eof();                 /* a waiting scanf() returns */
        }
        return;
    }
    if (e->type == SDL_WINDOWEVENT) {
        need_present = 1;                   /* uncovered, moved, ... */
        return;
    }
    if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button < 8
            && clicks[e->button.button] < 255) {
        clicks[e->button.button]++;
    }
    if (e->type == SDL_KEYDOWN && !e->key.repeat) {
        SDL_Scancode sc = e->key.keysym.scancode;
        if (sc < SDL_NUM_SCANCODES && presses[sc] < 255) { presses[sc]++; }
    }

    if (con_lines > 0) {                    /* typing into the console */
        if (e->type == SDL_TEXTINPUT) {
            for (const char *t = e->text.text; *t; t++) {
                unsigned char ch = (unsigned char)*t;
                if (ch >= 32 && ch < 127 && con_edit_len < CON_COLS - 1) {
                    con_edit[con_edit_len++] = (char)ch;
                    con_edit[con_edit_len] = '\0';
                }
            }
            need_present = 1;
        } else if (e->type == SDL_KEYDOWN) {
            SDL_Keycode k = e->key.keysym.sym;
            if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
                con_send_line();
            } else if (k == SDLK_BACKSPACE && con_edit_len > 0) {
                con_edit[--con_edit_len] = '\0';
                need_present = 1;
            } else if (k == SDLK_d && (e->key.keysym.mod & KMOD_CTRL)) {
                con_send_eof();
            }
        }
    }

    if (!view_controls) { return; }             /* the keys are the program's */
    switch (e->type) {
    case SDL_KEYDOWN:
        switch (e->key.keysym.sym) {
        case SDLK_SPACE:  paused = !paused; break;
        case SDLK_EQUALS: case SDLK_PLUS: case SDLK_KP_PLUS:
            zoom_at(1.25, win_w / 2.0, win_h / 2.0); break;
        case SDLK_MINUS: case SDLK_KP_MINUS:
            zoom_at(1 / 1.25, win_w / 2.0, win_h / 2.0); break;
        case SDLK_0: case SDLK_KP_0: case SDLK_HOME:
            reset_view(); break;
        case SDLK_LEFT:  view_x -= 50 / zoom; view_changed(); break;
        case SDLK_RIGHT: view_x += 50 / zoom; view_changed(); break;
        case SDLK_UP:    view_y -= 50 / zoom; view_changed(); break;
        case SDLK_DOWN:  view_y += 50 / zoom; view_changed(); break;
        default: break;
        }
        break;
    case SDL_MOUSEWHEEL: {
        int mx, my;
        SDL_GetMouseState(&mx, &my);
        if (e->wheel.y > 0) { zoom_at(1.25, mx, my); }
        if (e->wheel.y < 0) { zoom_at(1 / 1.25, mx, my); }
        break;
    }
    case SDL_MOUSEBUTTONDOWN:
        if (e->button.button == SDL_BUTTON_LEFT) { dragging = 1; }
        break;
    case SDL_MOUSEBUTTONUP:
        if (e->button.button == SDL_BUTTON_LEFT) { dragging = 0; }
        break;
    case SDL_MOUSEMOTION:
        if (dragging && (e->motion.xrel || e->motion.yrel)) {
            view_x -= e->motion.xrel / zoom;
            view_y -= e->motion.yrel / zoom;
            view_changed();
        }
        break;
    default:
        break;
    }
}

/* Save the picture as shown. Lock held. */
static int save_picture(const char *filename);

static int window_thread(void *unused)
{
    (void)unused;
    /* Ctrl+C in the terminal should stop the program, not just close the
     * window (SDL would otherwise catch it). */
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    int ok = SDL_Init(SDL_INIT_VIDEO) == 0;
    if (!ok) {
        fprintf(stderr, "canvas: cannot start graphics: %s\n", SDL_GetError());
        fprintf(stderr, "canvas: in Codespaces, open the 'desktop' port "
                        "(6080) from the Ports tab first.\n");
    }
    if (ok) {
        window = SDL_CreateWindow(base_title, SDL_WINDOWPOS_CENTERED,
                                  SDL_WINDOWPOS_CENTERED, win_w, win_h, 0);
        if (window) {
            renderer = SDL_CreateRenderer(window, -1,
                           SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE);
        }
        if (renderer) {
            cache = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888,
                                      SDL_TEXTUREACCESS_TARGET, win_w, win_h);
        }
        if (!cache) {
            fprintf(stderr, "canvas: cannot create window: %s\n", SDL_GetError());
            ok = 0;
        }
    }
    if (ok) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);   /* transparency */
        IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
    }

    SDL_LockMutex(lock);
    start_result = ok ? 0 : -1;
    SDL_CondBroadcast(wake);
    if (ok) { need_present = 1; }

    while (ok && !quit_wanted) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) { handle_event(&e); }

        const Uint8 *keys = SDL_GetKeyboardState(NULL);
        memcpy(key_state, keys, sizeof key_state);
        mouse_buttons = SDL_GetMouseState(&mouse_sx, &mouse_sy);

        if (reset_view_wanted) {
            reset_view_wanted = 0;
            reset_view();
        }
        if (con_lines > 0 && !con_text_on) { SDL_StartTextInput(); con_text_on = 1; }
        if (con_lines == 0 && con_text_on) { SDL_StopTextInput(); con_text_on = 0; }
        con_read_output();

        /* Programs that never call canvas_show() still see their drawing. */
        if (live_changed && !paused && SDL_GetTicks() - last_show >= AUTO_SHOW_MS) {
            show_locked();
        }
        if (con_lines > 0 && SDL_GetTicks() % 500 < TICK_MS) {
            need_present = 1;                        /* the blinking cursor */
        }

        if (save_wanted) {
            show_locked();
            present();
            save_result = save_picture(save_name);
            save_wanted = 0;
            SDL_CondBroadcast(wake);
        }
        if (need_present && !closed) { present(); }

        SDL_UnlockMutex(lock);
        SDL_Delay(TICK_MS);
        SDL_LockMutex(lock);
    }
    SDL_UnlockMutex(lock);

    for (int i = 0; i < nimages; i++) {
        if (images[i].tex) { SDL_DestroyTexture(images[i].tex); }
        images[i].tex = NULL;
    }
    if (pixel_tex) { SDL_DestroyTexture(pixel_tex); }
    if (cache) { SDL_DestroyTexture(cache); }
    if (renderer) { SDL_DestroyRenderer(renderer); }
    if (window) { SDL_DestroyWindow(window); }
    pixel_tex = NULL; cache = NULL; renderer = NULL; window = NULL;
    IMG_Quit();
    SDL_Quit();
    return 0;
}

/* ------------------------------------------------------------------ */
/* Opening and closing                                                 */
/* ------------------------------------------------------------------ */

static void console_off(void);

/* When main() returns, keep the finished picture up until the window is
 * closed, so a program doesn't have to end with canvas_wait_for_close(). */
static void at_exit(void)
{
    if (!is_open) { return; }
    fflush(stdout);
    if (!closed) {
        SDL_LockMutex(lock);
        show_locked();
        SDL_UnlockMutex(lock);
        if (con_lines > 0) {
            printf("\n(Finished. Close the window to end.)");
            fflush(stdout);
        } else {
            fprintf(stderr, "canvas: the program has finished; close its window to end it.\n");
        }
        canvas_wait_for_close();
    }
    canvas_close();
}

int canvas_open(int width, int height, const char *title)
{
    if (is_open) { return 0; }
    if (width < 1 || height < 1) { return -1; }

    /* In Codespaces the browser desktop is X display :1. */
    if (!getenv("DISPLAY")) { setenv("DISPLAY", ":1", 0); }

    if (!lock) { lock = SDL_CreateMutex(); }
    if (!wake) { wake = SDL_CreateCond(); }
    if (!lock || !wake) {
        fprintf(stderr, "canvas: cannot start: %s\n", SDL_GetError());
        return -1;
    }
    snprintf(base_title, sizeof base_title, "%s", title ? title : "canvas");
    win_w = width;
    win_h = height;
    closed = quit_wanted = 0;
    zoom = 1.0;
    view_x = view_y = 0;
    view_controls = paused = dragging = 0;
    memset(presses, 0, sizeof presses);
    memset(clicks, 0, sizeof clicks);
    memset(key_state, 0, sizeof key_state);
    live.n = shown.n = 0;
    cache_ok = 0;
    ncached = 0;
    start_result = 1;

    thread = SDL_CreateThread(window_thread, "canvas", NULL);
    if (!thread) {
        fprintf(stderr, "canvas: cannot start: %s\n", SDL_GetError());
        return -1;
    }
    SDL_LockMutex(lock);
    while (start_result == 1) { SDL_CondWait(wake, lock); }
    int ok = start_result == 0;
    SDL_UnlockMutex(lock);
    if (!ok) {
        SDL_WaitThread(thread, NULL);
        thread = NULL;
        return -1;
    }

    is_open = 1;
    open_ticks = SDL_GetTicks();
    if (!exit_hook) {
        atexit(at_exit);
        exit_hook = 1;
    }
    canvas_clear(18, 18, 24);
    canvas_color(255, 255, 255);
    canvas_show();
    return 0;
}

void canvas_close(void)
{
    if (!is_open) { return; }
    console_off();
    SDL_LockMutex(lock);
    quit_wanted = 1;
    SDL_UnlockMutex(lock);
    SDL_WaitThread(thread, NULL);
    thread = NULL;
    is_open = 0;

    for (int i = 0; i < nimages; i++) {
        if (images[i].surface) { SDL_FreeSurface(images[i].surface); }
        images[i].surface = NULL;
    }
    nimages = 0;
    free(pixels);
    pixels = NULL;
    pixels_used = pixels_dirty = 0;
    free(live.items);
    free(shown.items);
    memset(&live, 0, sizeof live);
    memset(&shown, 0, sizeof shown);
}

/* ------------------------------------------------------------------ */
/* Drawing                                                             */
/* ------------------------------------------------------------------ */

void canvas_clear(int r, int g, int b)
{
    if (!is_open) { return; }
    SDL_LockMutex(lock);
    bg_r = clamp255(r);
    bg_g = clamp255(g);
    bg_b = clamp255(b);
    live.n = 0;                 /* forget everything drawn so far */
    live_gen++;
    live_changed = 1;
    if (pixels && pixels_used) {  /* and empty the pixel layer */
        memset(pixels, 0, (size_t)win_w * win_h * sizeof *pixels);
        pixels_used = 0;
        pixels_dirty = 1;
    }
    SDL_UnlockMutex(lock);
}

void canvas_color(int r, int g, int b)
{
    canvas_color_alpha(r, g, b, 255);
}

void canvas_color_alpha(int r, int g, int b, int alpha)
{
    cur_r = clamp255(r);
    cur_g = clamp255(g);
    cur_b = clamp255(b);
    cur_a = clamp255(alpha);
}

void canvas_line(double x1, double y1, double x2, double y2)
{
    record(x1, y1, x2, y2, 0);
}

void canvas_dashed_line(double x1, double y1, double x2, double y2,
                        double dash_length)
{
    if (!(dash_length > 0)) { dash_length = 6; }

    /* The pattern carries over between calls: are we in a dash or a gap,
     * and how much of it is left? A new dash length starts a fresh one. */
    if (dash_length != dash_size || !(dash_left > 0)) {
        dash_size = dash_length;
        dash_on   = 1;
        dash_left = dash_length;
    }

    double len  = hypot(x2 - x1, y2 - y1);
    double done = 0;
    while (done < len) {
        double piece = dash_left;
        int    last  = piece >= len - done;
        if (last) { piece = len - done; }

        if (dash_on) {
            double t0 = done / len, t1 = last ? 1.0 : (done + piece) / len;
            record(x1 + (x2 - x1) * t0, y1 + (y2 - y1) * t0,
                   x1 + (x2 - x1) * t1, y1 + (y2 - y1) * t1, 0);
        }
        dash_left -= piece;
        if (dash_left <= dash_size * 1e-9) {
            dash_on   = !dash_on;
            dash_left = dash_size;
        }
        if (last) { break; }
        done += piece;
    }
}

void canvas_circle(double cx, double cy, double radius)
{
    int n = 64 + (int)(radius * 0.8);    /* smooth even when zoomed in a lot */
    if (n > 1024) { n = 1024; }
    double prev_x = cx + radius, prev_y = cy;
    for (int i = 1; i <= n; i++) {
        double a = 2 * 3.14159265358979323846 * i / n;
        double x = cx + radius * cos(a), y = cy + radius * sin(a);
        record(prev_x, prev_y, x, y, 0);
        prev_x = x;
        prev_y = y;
    }
}

void canvas_point(double x, double y)
{
    record(x, y, x, y, 1);
}

void canvas_text(double x, double y, double size, const char *text)
{
    if (!text || !(size > 0)) { return; }
    stroke_text(x, y, size, text, record_line);
}

double canvas_text_width(double size, const char *text)
{
    if (!text || !(size > 0)) { return 0; }
    int longest = 0, len = 0;
    for (const char *c = text; ; c++) {
        if (*c == '\n' || *c == '\0') {
            if (len > longest) { longest = len; }
            len = 0;
            if (!*c) { break; }
        } else {
            len++;
        }
    }
    if (longest == 0) { return 0; }
    return (longest * GLYPH_ADVANCE - 2.0) * size / 6.0;   /* no gap after the last */
}

void canvas_marker(double x, double y)
{
    if (!is_open) { return; }
    SDL_LockMutex(lock);
    marker_on = 1;
    marker_x = x;
    marker_y = y;
    need_present = 1;
    SDL_UnlockMutex(lock);
}

void canvas_hide_marker(void)
{
    if (!is_open) { return; }
    SDL_LockMutex(lock);
    marker_on = 0;
    need_present = 1;
    SDL_UnlockMutex(lock);
}

int canvas_show(void)
{
    if (!is_open) { return 0; }
    SDL_LockMutex(lock);
    show_locked();
    while (paused && !closed) {             /* SPACE in viewing mode */
        SDL_UnlockMutex(lock);
        SDL_Delay(20);
        SDL_LockMutex(lock);
    }
    int still_open = !closed;
    SDL_UnlockMutex(lock);
    return still_open;
}

void canvas_wait(int milliseconds)
{
    if (is_open) {
        SDL_LockMutex(lock);
        show_locked();                      /* make sure the latest is visible */
        SDL_UnlockMutex(lock);
    }
    if (milliseconds > 0) { SDL_Delay((Uint32)milliseconds); }
}

void canvas_wait_for_close(void)
{
    if (!is_open) { return; }
    canvas_show();
    for (;;) {
        SDL_LockMutex(lock);
        int done = closed;
        SDL_UnlockMutex(lock);
        if (done) { break; }
        SDL_Delay(20);
    }
}

void canvas_view_controls(int on)
{
    if (!is_open) { return; }
    SDL_LockMutex(lock);
    view_controls = on ? 1 : 0;
    if (!view_controls) {
        paused = 0;
        dragging = 0;
        reset_view_wanted = 1;
    }
    SDL_UnlockMutex(lock);
}

/* ------------------------------------------------------------------ */
/* Filled shapes                                                       */
/* ------------------------------------------------------------------ */

void canvas_rect(double x, double y, double width, double height)
{
    canvas_line(x, y, x + width, y);
    canvas_line(x + width, y, x + width, y + height);
    canvas_line(x + width, y + height, x, y + height);
    canvas_line(x, y + height, x, y);
}

void canvas_fill_rect(double x, double y, double width, double height)
{
    record_triangle(x, y, x + width, y, x + width, y + height);
    record_triangle(x, y, x + width, y + height, x, y + height);
}

void canvas_fill_circle(double cx, double cy, double radius)
{
    int n = 32 + (int)(radius * 0.5);
    if (n > 512) { n = 512; }
    double prev_x = cx + radius, prev_y = cy;
    for (int i = 1; i <= n; i++) {
        double a = 2 * 3.14159265358979323846 * i / n;
        double x = cx + radius * cos(a), y = cy + radius * sin(a);
        record_triangle(cx, cy, prev_x, prev_y, x, y);
        prev_x = x;
        prev_y = y;
    }
}

/* Twice the signed area of triangle a, b, c: which way it turns. */
static double turn(double ax, double ay, double bx, double by, double cx, double cy)
{
    return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

/* Fill any simple polygon, concave ones included, by "ear clipping": cut
 * off one corner triangle at a time, choosing corners that point outward
 * and have no other corner inside them. */
void canvas_fill_polygon(const double x[], const double y[], int n)
{
    if (!x || !y || n < 3) { return; }
    int *idx = malloc((size_t)n * sizeof *idx);
    if (!idx) { return; }

    double area = 0;                      /* its sign says which way round */
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        area += x[i] * y[j] - x[j] * y[i];
    }
    for (int i = 0; i < n; i++) {
        idx[i] = area > 0 ? i : n - 1 - i;   /* always the same way round */
    }

    int m = n;
    while (m > 3) {
        int cut = -1;
        for (int i = 0; i < m && cut < 0; i++) {
            int a = idx[(i + m - 1) % m], b = idx[i], c = idx[(i + 1) % m];
            if (turn(x[a], y[a], x[b], y[b], x[c], y[c]) <= 0) { continue; }  /* dent */
            int empty = 1;
            for (int k = 0; k < m && empty; k++) {
                int q = idx[k];
                if (q == a || q == b || q == c) { continue; }
                if (turn(x[a], y[a], x[b], y[b], x[q], y[q]) >= 0
                        && turn(x[b], y[b], x[c], y[c], x[q], y[q]) >= 0
                        && turn(x[c], y[c], x[a], y[a], x[q], y[q]) >= 0) {
                    empty = 0;                   /* another corner is inside */
                }
            }
            if (empty) { cut = i; }
        }
        if (cut < 0) { break; }                      /* edges cross: give up below */
        int a = idx[(cut + m - 1) % m], b = idx[cut], c = idx[(cut + 1) % m];
        record_triangle(x[a], y[a], x[b], y[b], x[c], y[c]);
        for (int k = cut; k < m - 1; k++) { idx[k] = idx[k + 1]; }
        m--;
    }
    for (int k = 1; k + 1 < m; k++) {            /* the last triangle (or a fan) */
        record_triangle(x[idx[0]], y[idx[0]], x[idx[k]], y[idx[k]],
                        x[idx[k + 1]], y[idx[k + 1]]);
    }
    free(idx);
}

/* ------------------------------------------------------------------ */
/* Pictures from files                                                 */
/* ------------------------------------------------------------------ */

/* The loaded copy of this file, reading it the first time. -1 if it can't
 * be read (the reason is printed once). Lock held. */
static int find_image_locked(const char *filename)
{
    for (int i = 0; i < nimages; i++) {
        if (strcmp(images[i].name, filename) == 0) {
            return images[i].surface ? i : -1;
        }
    }
    if (nimages == MAX_IMAGES) {
        fprintf(stderr, "canvas: too many different pictures (the limit is %d)\n",
                MAX_IMAGES);
        return -1;
    }
    Image *im = &images[nimages++];
    snprintf(im->name, sizeof im->name, "%s", filename);
    im->tex = NULL;
    im->surface = IMG_Load(filename);
    if (!im->surface) {
        fprintf(stderr, "canvas: can't load picture %s: %s\n", filename, IMG_GetError());
        return -1;
    }
    return nimages - 1;
}

int canvas_image(const char *filename, double x, double y, double width, double height)
{
    if (!is_open || !filename) { return -1; }
    SDL_LockMutex(lock);
    int i = find_image_locked(filename);
    int result = -1;
    if (i >= 0) {
        double iw = images[i].surface->w, ih = images[i].surface->h;
        double w = width, h = height;
        if (w <= 0 && h <= 0) {                   /* natural size */
            w = iw;
            h = ih;
        } else if (w <= 0) {                      /* keep the shape */
            w = h * iw / ih;
        } else if (h <= 0) {
            h = w * ih / iw;
        }
        Prim *p = new_prim_locked(PRIM_IMAGE);
        if (p) {
            p->x1 = x; p->y1 = y;
            p->x2 = w; p->y2 = h;
            p->image = i;
            result = 0;
        }
    }
    SDL_UnlockMutex(lock);
    return result;
}

int canvas_image_size(const char *filename, int *width, int *height)
{
    if (!is_open || !filename) { return -1; }
    SDL_LockMutex(lock);
    int i = find_image_locked(filename);
    if (i >= 0) {
        if (width) { *width = images[i].surface->w; }
        if (height) { *height = images[i].surface->h; }
    }
    SDL_UnlockMutex(lock);
    return i >= 0 ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* The pixel layer                                                     */
/* ------------------------------------------------------------------ */

static int make_pixel_layer_locked(void)
{
    if (pixels) { return 0; }
    pixels = calloc((size_t)win_w * win_h, sizeof *pixels);
    if (!pixels) {
        fprintf(stderr, "canvas: not enough memory for the pixel layer\n");
        return -1;
    }
    return 0;
}

void canvas_set_pixel(int x, int y, int r, int g, int b)
{
    if (!is_open || x < 0 || y < 0 || x >= win_w || y >= win_h) { return; }
    SDL_LockMutex(lock);
    if (make_pixel_layer_locked() == 0) {
        pixels[(size_t)y * win_w + x] = 0xFF000000u | ((Uint32)clamp255(r) << 16)
                                      | ((Uint32)clamp255(g) << 8) | clamp255(b);
        pixels_used = 1;
        pixels_dirty = 1;
        live_changed = 1;
    }
    SDL_UnlockMutex(lock);
}

int canvas_get_pixel(int x, int y, int *r, int *g, int *b)
{
    if (!is_open || x < 0 || y < 0 || x >= win_w || y >= win_h) { return 0; }
    SDL_LockMutex(lock);
    Uint32 c = pixels ? pixels[(size_t)y * win_w + x] : 0;
    if ((c >> 24) == 0) {                        /* nothing set here */
        if (r) { *r = bg_r; }
        if (g) { *g = bg_g; }
        if (b) { *b = bg_b; }
    } else {
        if (r) { *r = (int)((c >> 16) & 0xFF); }
        if (g) { *g = (int)((c >> 8) & 0xFF); }
        if (b) { *b = (int)(c & 0xFF); }
    }
    SDL_UnlockMutex(lock);
    return 1;
}

int canvas_load_pixels(const char *filename, int x, int y)
{
    if (!is_open || !filename) { return -1; }
    SDL_Surface *loaded = IMG_Load(filename);
    if (!loaded) {
        fprintf(stderr, "canvas: can't load picture %s: %s\n", filename, IMG_GetError());
        return -1;
    }
    SDL_Surface *s = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(loaded);
    if (!s) { return -1; }
    SDL_LockMutex(lock);
    int result = make_pixel_layer_locked();
    if (result == 0) {
        for (int row = 0; row < s->h; row++) {
            int py = y + row;
            if (py < 0 || py >= win_h) { continue; }
            const Uint32 *src = (const Uint32 *)((const Uint8 *)s->pixels
                                                 + (size_t)row * s->pitch);
            for (int col = 0; col < s->w; col++) {
                int px = x + col;
                if (px >= 0 && px < win_w) { pixels[(size_t)py * win_w + px] = src[col]; }
            }
        }
        pixels_used = 1;
        pixels_dirty = 1;
        live_changed = 1;
    }
    SDL_UnlockMutex(lock);
    SDL_FreeSurface(s);
    return result;
}

/* ------------------------------------------------------------------ */
/* Saving the picture                                                  */
/* ------------------------------------------------------------------ */

/* Does name end in .ext, ignoring upper/lower case? */
static int has_extension(const char *name, const char *ext)
{
    const char *dot = strrchr(name, '.');
    if (!dot) { return 0; }
    for (dot++; *dot && *ext; dot++, ext++) {
        if (tolower((unsigned char)*dot) != *ext) { return 0; }
    }
    return *dot == '\0' && *ext == '\0';
}

/* Window thread, lock held, cache up to date. */
static int save_picture(const char *filename)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, win_w, win_h, 32,
                                                    SDL_PIXELFORMAT_ARGB8888);
    if (!s) { return -1; }
    SDL_SetRenderTarget(renderer, cache);
    int rc = SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_ARGB8888,
                                  s->pixels, s->pitch);
    SDL_SetRenderTarget(renderer, NULL);
    if (rc == 0) {
        if (has_extension(filename, "png")) {
            rc = IMG_SavePNG(s, filename);
        } else if (has_extension(filename, "jpg") || has_extension(filename, "jpeg")) {
            rc = IMG_SaveJPG(s, filename, 90);
        } else {
            rc = SDL_SaveBMP(s, filename);
        }
    }
    if (rc != 0) {
        fprintf(stderr, "canvas: can't save %s: %s\n", filename, SDL_GetError());
    }
    SDL_FreeSurface(s);
    return rc == 0 ? 0 : -1;
}

int canvas_save(const char *filename)
{
    if (!is_open || !filename) { return -1; }
    SDL_LockMutex(lock);
    if (closed) {
        SDL_UnlockMutex(lock);
        return -1;
    }
    snprintf(save_name, sizeof save_name, "%s", filename);
    save_wanted = 1;                              /* the window thread saves it */
    while (save_wanted) { SDL_CondWait(wake, lock); }
    int result = save_result;
    SDL_UnlockMutex(lock);
    return result;
}

/* ------------------------------------------------------------------ */
/* The keyboard, the mouse and the clock                               */
/* ------------------------------------------------------------------ */

/* Which physical key a canvas key means. */
static SDL_Scancode scancode_of(int key)
{
    switch (key) {
    case CANVAS_KEY_LEFT:      return SDL_SCANCODE_LEFT;
    case CANVAS_KEY_RIGHT:     return SDL_SCANCODE_RIGHT;
    case CANVAS_KEY_UP:        return SDL_SCANCODE_UP;
    case CANVAS_KEY_DOWN:      return SDL_SCANCODE_DOWN;
    case CANVAS_KEY_BACKSPACE: return SDL_SCANCODE_BACKSPACE;
    case ' ':                  return SDL_SCANCODE_SPACE;
    case '\n': case '\r':      return SDL_SCANCODE_RETURN;
    default: break;
    }
    if (key >= 'A' && key <= 'Z') { key += 'a' - 'A'; }
    if (key >= 'a' && key <= 'z') { return (SDL_Scancode)(SDL_SCANCODE_A + (key - 'a')); }
    if (key >= '1' && key <= '9') { return (SDL_Scancode)(SDL_SCANCODE_1 + (key - '1')); }
    if (key == '0') { return SDL_SCANCODE_0; }
    return SDL_SCANCODE_UNKNOWN;
}

int canvas_key_down(int key)
{
    SDL_Scancode sc = scancode_of(key);
    if (!is_open || sc == SDL_SCANCODE_UNKNOWN) { return 0; }
    SDL_LockMutex(lock);
    int down = key_state[sc] ? 1 : 0;
    SDL_UnlockMutex(lock);
    return down;
}

int canvas_key_pressed(int key)
{
    SDL_Scancode sc = scancode_of(key);
    if (!is_open || sc == SDL_SCANCODE_UNKNOWN) { return 0; }
    SDL_LockMutex(lock);
    int pressed = presses[sc] > 0;
    if (pressed) { presses[sc]--; }
    SDL_UnlockMutex(lock);
    return pressed;
}

double canvas_time(void)
{
    if (!is_open) { return 0.0; }
    return (SDL_GetTicks() - open_ticks) / 1000.0;
}

void canvas_mouse(double *x, double *y)
{
    double mx = 0, my = 0;
    if (is_open) {
        SDL_LockMutex(lock);
        mx = view_x + mouse_sx / zoom;             /* screen -> canvas units */
        my = view_y + mouse_sy / zoom;
        SDL_UnlockMutex(lock);
    }
    if (x) { *x = mx; }
    if (y) { *y = my; }
}

int canvas_mouse_down(int button)
{
    if (!is_open || button < 1 || button > 3) { return 0; }
    SDL_LockMutex(lock);
    int down = (mouse_buttons & SDL_BUTTON(button)) ? 1 : 0;
    SDL_UnlockMutex(lock);
    return down;
}

int canvas_mouse_clicked(int button)
{
    if (!is_open || button < 1 || button > 3) { return 0; }
    SDL_LockMutex(lock);
    int clicked = clicks[button] > 0;
    if (clicked) { clicks[button]--; }
    SDL_UnlockMutex(lock);
    return clicked;
}

/* ------------------------------------------------------------------ */
/* The console: printf() and scanf() in the window                     */
/* ------------------------------------------------------------------ */

static void console_off(void)
{
    if (saved_stdout < 0) { return; }
    fflush(stdout);
    SDL_LockMutex(lock);
    con_read_output();                            /* show the last of it */
    con_lines = 0;
    need_present = 1;
    SDL_UnlockMutex(lock);
    dup2(saved_stdout, STDOUT_FILENO);
    dup2(saved_stdin, STDIN_FILENO);
    close(saved_stdout);
    close(saved_stdin);
    saved_stdout = saved_stdin = -1;
    SDL_LockMutex(lock);
    if (con_out >= 0) { close(con_out); }
    if (con_in >= 0) { close(con_in); }
    con_out = con_in = -1;
    SDL_UnlockMutex(lock);
    clearerr(stdin);
}

int canvas_console(int lines)
{
    if (!is_open) { return -1; }
    if (lines <= 0) {
        console_off();
        return 0;
    }
    int max_lines = (int)((win_h - 16) / (LINE_ADVANCE * CON_SIZE / 6.0));
    if (lines > max_lines) { lines = max_lines; }
    if (lines < 1) { return -1; }

    if (saved_stdout < 0) {                       /* not on yet: connect the pipes */
        int out[2], in[2];
        if (pipe(out) != 0) { return -1; }
        if (pipe(in) != 0) {
            close(out[0]);
            close(out[1]);
            return -1;
        }
        fflush(stdout);
        saved_stdout = dup(STDOUT_FILENO);
        saved_stdin = dup(STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);              /* printf() now writes to the pipe */
        close(out[1]);
        dup2(in[0], STDIN_FILENO);                /* and scanf() reads from the other */
        close(in[0]);
        fcntl(out[0], F_SETFL, fcntl(out[0], F_GETFL) | O_NONBLOCK);
        /* No buffering, so a prompt without '\n' shows before scanf() waits. */
        setvbuf(stdout, NULL, _IONBF, 0);
        clearerr(stdin);
        SDL_LockMutex(lock);
        con_out = out[0];
        con_in = in[1];
        con_eof_sent = 0;
        SDL_UnlockMutex(lock);
    }
    SDL_LockMutex(lock);
    con_lines = lines;
    need_present = 1;
    SDL_UnlockMutex(lock);
    return 0;
}
