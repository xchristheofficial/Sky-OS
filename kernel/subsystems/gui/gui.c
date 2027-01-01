/* Sky Kernel — Sky OS graphical desktop (kernel/subsystems/gui/).
 *
 * A small but complete window manager on the Bochs-VBE linear
 * framebuffer: gradient wallpaper with soft glows, desktop icons,
 * movable/resizable-feel windows (drag, minimize, maximize, close),
 * a taskbar with running-app buttons + live clock, a start menu,
 * and seven native apps — Terminal (the real Sky Shell), Files
 * (SkyFS browser), Sky AI (chat assistant driving the same shell
 * engine), Paint (mouse drawing), System Monitor (live CPU graph),
 * Settings (wallpaper/accent themes) and About.
 *
 * Input: PS/2 keyboard + mouse (polled), plus COM1 serial routed
 * into the Terminal app so headless QEMU tests drive the desktop
 * over stdio exactly as they drove the text shell. Rendering is
 * damage-based: full scene redraws only when something changed,
 * with a save/restore cursor overlay for smooth mouse movement. */

#include "gui.h"
#include "framebuffer.h"
#include "mouse.h"
#include "terminal.h"
#include "shell.h"
#include "keyboard.h"
#include "serial.h"
#include "timer.h"
#include "rtc.h"
#include "kstring.h"
#include "io.h"

#define COL(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))
#define TASKBAR_H 44
#define TITLE_H   34
#define PROMPT    "sky@skyos:~$ "

/* ── small helpers ── */
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static int isqrt_int(int v) {
    if (v <= 0) return 0;
    int r = 0;
    int bit = 1 << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

static uint32_t lerp_color(uint32_t a, uint32_t b, int t) { /* t: 0..255 */
    uint32_t ca[3] = {(a >> 16) & 0xFFu, (a >> 8) & 0xFFu, a & 0xFFu};
    uint32_t cb[3] = {(b >> 16) & 0xFFu, (b >> 8) & 0xFFu, b & 0xFFu};
    uint32_t o[3];
    for (int i = 0; i < 3; i++) o[i] = (ca[i] * (uint32_t)(255 - t) + cb[i] * (uint32_t)t) / 255u;
    return (o[0] << 16) | (o[1] << 8) | o[2];
}

static void fmt_u32(char *dst, unsigned v) {
    char tmp[12];
    int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v > 0) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    int i = 0;
    while (n > 0) dst[i++] = tmp[--n];
    dst[i] = '\0';
}

static void fmt_pad2(char *dst, unsigned v) {
    dst[0] = (char)('0' + (v / 10u) % 10u);
    dst[1] = (char)('0' + v % 10u);
    dst[2] = '\0';
}

/* Text drawn with a hard right clip so app text never bleeds
 * outside its window content rect. */
static void dtext(int x, int y, const char *s, uint32_t color, int scale, int clip_x, int clip_w) {
    int limit = clip_x + clip_w;
    int cx = x;
    for (; *s; s++) {
        if (cx + 8 * scale > limit) break;
        fb_draw_char(cx, y, *s, color, scale);
        cx += 8 * scale;
    }
}

static void draw_text_centered(int cx, int y, const char *s, uint32_t color, int scale) {
    fb_draw_text(cx - fb_text_width(s, scale) / 2, y, s, color, scale);
}

static void draw_diamond(int cx, int cy, int r, uint32_t color) {
    for (int dy = -r; dy <= r; dy++) {
        int half = r - (dy < 0 ? -dy : dy);
        fb_fill_rect(cx - half, cy + dy, 2 * half + 1, 1, color);
    }
}


/* Thick Bresenham line (icon glyphs, graph traces, cursor tools). */
static void draw_line(int x1, int y1, int x2, int y2, uint32_t color, int thick) {
    if (thick < 1) thick = 1;
    int dx = x2 - x1, dy = y2 - y1;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps == 0) steps = 1;
    for (int i = 0; i <= steps; i++) {
        int px = x1 + dx * i / steps;
        int py = y1 + dy * i / steps;
        fb_fill_rect(px - thick / 2, py - thick / 2, thick, thick, color);
    }
}

static void draw_circle_outline(int cx, int cy, int r, uint32_t color, int thick) {
    if (r < 0) return;
    if (thick < 1) thick = 1;
    for (int dy = -r; dy <= r; dy++) {
        int half = isqrt_int(r * r - dy * dy);
        int tt = thick;
        if (2 * half + 1 < tt) tt = 2 * half + 1;
        fb_fill_rect(cx - half, cy + dy, tt, 1, color);
        fb_fill_rect(cx + half - tt + 1, cy + dy, tt, 1, color);
    }
}

static void draw_diamond_outline(int cx, int cy, int r, uint32_t color, int thick) {
    if (r < 0) return;
    if (thick < 1) thick = 1;
    for (int dy = -r; dy <= r; dy++) {
        int half = r - (dy < 0 ? -dy : dy);
        int tt = thick;
        if (2 * half + 1 < tt) tt = 2 * half + 1;
        fb_fill_rect(cx - half, cy + dy, tt, 1, color);
        fb_fill_rect(cx + half - tt + 1, cy + dy, tt, 1, color);
    }
}

/* Letter-spaced text for micro-labels and headings. */
static int text_width_tracked(const char *s, int scale, int tracking) {
    int n = 0;
    for (const char *p = s; *p; p++) n++;
    if (n == 0) return 0;
    return fb_text_width(s, scale) + tracking * (n - 1);
}

static void draw_text_tracked(int x, int y, const char *s, uint32_t color, int scale, int tracking) {
    int cx = x;
    for (; *s; s++) {
        fb_draw_char(cx, y, *s, color, scale);
        cx += 8 * scale + tracking;
    }
}

static void draw_text_centered_tracked(int cx, int y, const char *s, uint32_t color, int scale, int tracking) {
    draw_text_tracked(cx - text_width_tracked(s, scale, tracking) / 2, y, s, color, scale, tracking);
}

/* Text with a hard drop shadow (wallpaper labels, splash, widgets). */
static void draw_text_shadow(int x, int y, const char *s, uint32_t color, int scale) {
    fb_draw_text(x + scale, y + scale, s, COL(6, 10, 22), scale);
    fb_draw_text(x, y, s, color, scale);
}

static void draw_text_centered_shadow(int cx, int y, const char *s, uint32_t color, int scale) {
    int x = cx - fb_text_width(s, scale) / 2;
    draw_text_shadow(x, y, s, color, scale);
}

/* Four-point sparkle (Sky AI motif): union of a tall and wide diamond
 * with concave sides. */
static void draw_sparkle(int cx, int cy, int r, uint32_t color) {
    if (r < 2) { fb_fill_circle(cx, cy, r, color); return; }
    for (int dy = -r; dy <= r; dy++) {
        int ady = dy < 0 ? -dy : dy;
        int half = (r - ady) * (r - ady) / r;
        fb_fill_rect(cx - half, cy + dy, 2 * half + 1, 1, color);
    }
    for (int dx = -r; dx <= r; dx++) {
        int adx = dx < 0 ? -dx : dx;
        int half = (r - adx) * (r - adx) / r;
        fb_fill_rect(cx + dx, cy - half, 1, 2 * half + 1, color);
    }
}

/* ── themes & apps ── */
typedef struct { uint32_t top, bot, accent, glow; const char *name; int stars; uint32_t ridge; int sun; } Theme;
static const Theme THEMES[4] = {
    { COL(38, 34, 96),   COL(10, 60, 92),   COL(56, 189, 248), COL(125, 211, 252), "Aurora",   130, COL(27, 25, 72), 0 },
    { COL(8, 120, 160),  COL(10, 48, 84),   COL(45, 212, 191), COL(153, 246, 228), "Ocean",    40,  COL(5, 42, 66), 0 },
    { COL(110, 38, 62),  COL(28, 24, 68),   COL(251, 191, 36), COL(253, 186, 116), "Sunset",   60,  COL(32, 18, 58), 1 },
    { COL(71, 85, 105),  COL(13, 20, 36),   COL(148, 163, 184), COL(203, 213, 225), "Graphite", 0,   COL(8, 12, 24), 0 },
};
static int theme_idx = 0;
static uint32_t g_accent = COL(56, 189, 248);
static int g_shadows = 1;
static int g_glass = 1;

enum { APP_TERMINAL = 0, APP_FILES, APP_SKYAI, APP_PAINT, APP_CALC, APP_MINES, APP_NOTES, APP_CLOCK, APP_STORE, APP_MONITOR, APP_SETTINGS, APP_ABOUT, APP_COUNT };

typedef struct {
    const char *name;
    const char *desc;
    const char *mono;
    uint32_t color;
    int x, y, w, h;
} AppMeta;

static const AppMeta APPS[APP_COUNT] = {
    { "Terminal", "Sky Shell + serial", "Te", COL(13, 148, 184),  80, 64, 700, 470 },
    { "Files",    "Browse SkyFS folders", "Fi", COL(217, 119, 6), 190, 96, 540, 430 },
    { "Sky AI",   "Ask the OS anything",  "AI", COL(124, 58, 237), 300, 110, 580, 460 },
    { "Paint",    "Draw with the mouse",  "Pa", COL(219, 39, 119), 130, 48, 660, 510 },
    { "Calculator", "Everyday arithmetic", "Ca", COL(13, 148, 136), 596, 168, 320, 452 },
    { "Minesweeper", "Classic mine hunt", "Ms", COL(190, 24, 24), 150, 100, 360, 476 },
    { "Notes", "Plain-text editor", "No", COL(234, 179, 8), 430, 80, 520, 480 },
    { "Clock", "Stopwatch + timer", "Cl", COL(79, 70, 229), 380, 120, 460, 430 },
    { "Sky Store", "Get more apps", "St", COL(99, 102, 241), 300, 90, 600, 470 },
    { "Monitor",  "CPU + system status",  "Mo", COL(5, 150, 105), 370, 84, 540, 430 },
    { "Settings", "Wallpaper + accents",  "Se", COL(71, 85, 105), 310, 120, 580, 430 },
    { "About Sky", "System information",  "i",  COL(37, 99, 235), 340, 150, 470, 390 },
};

typedef struct {
    int type, used, minimized, maximized;
    int x, y, w, h;
    int sx, sy, sw, sh; /* saved rect while maximized */
    int snapped;        /* 0 = free, 1 = left half, 2 = right half, 3-6 = corner quarters */
} Window;

static Window g_windows[APP_COUNT];
static int g_zorder[APP_COUNT];
static int g_zcount = 0;
static int g_start_open = 0;
static int cal_open = 0;   /* calendar popup visible */
static int hover_icon = -1, hover_menu_row = -1;
static int g_need_render = 1;
static int g_fw = 1024, g_fh = 768;
static int g_blink = 1;

static void app_content_draw(Window *w, int cx, int cy, int cw, int ch);
static void launch_app(int type);
static void ui_beep(uint32_t freq, int ms);
static void clipboard_copy(const char *s, int n);
static int point_in(int mx, int my, int x, int y, int w, int h);

static int focused_type(void) {
    for (int i = g_zcount - 1; i >= 0; i--) {
        int t = g_zorder[i];
        if (g_windows[t].used && !g_windows[t].minimized) return t;
    }
    return -1;
}

static void bring_to_front(int type) {
    int idx = -1;
    for (int i = 0; i < g_zcount; i++) if (g_zorder[i] == type) idx = i;
    if (idx >= 0) {
        for (int i = idx; i < g_zcount - 1; i++) g_zorder[i] = g_zorder[i + 1];
        g_zcount--;
    }
    g_zorder[g_zcount++] = type;
}

static void remove_from_z(int type) {
    for (int i = 0; i < g_zcount; i++) {
        if (g_zorder[i] == type) {
            for (int j = i; j < g_zcount - 1; j++) g_zorder[j] = g_zorder[j + 1];
            g_zcount--;
            return;
        }
    }
}

/* window open/close fade animation state */
static int win_anim_type = -1;
static uint32_t win_anim_start = 0;
static int win_anim_mode = 0; /* 0=none, 1=open fade-in, 2=close fade-out */

static void close_app_now(int type) {
    Window *w = &g_windows[type];
    w->used = 0;
    w->minimized = 0;
    w->maximized = 0;
    w->snapped = 0;
    remove_from_z(type);
    g_need_render = 1;
}

static void anim_finish(void) {
    if (win_anim_mode == 2 && win_anim_type >= 0) close_app_now(win_anim_type);
    win_anim_mode = 0;
    win_anim_type = -1;
}

static void close_app(int type) {
    if (!g_windows[type].used) return;
    if (win_anim_mode) anim_finish();
    if (!g_windows[type].used) return;
    /* fade out over 180ms, then really close (see anim_finish) */
    win_anim_mode = 2;
    win_anim_type = type;
    win_anim_start = timer_uptime_ms();
    g_need_render = 1;
}

static void launch_app(int type) {
    Window *w = &g_windows[type];
    int fresh = !w->used;
    if (!w->used) {
        w->type = type;
        w->used = 1;
        w->minimized = 0;
        w->maximized = 0;
        w->snapped = 0;
        w->x = APPS[type].x; w->y = APPS[type].y;
        w->w = APPS[type].w; w->h = APPS[type].h;
    } else {
        w->minimized = 0;
    }
    bring_to_front(type);
    if (fresh) {
        ui_beep(880, 45);
        if (win_anim_mode) anim_finish();
        win_anim_mode = 1;
        win_anim_type = type;
        win_anim_start = timer_uptime_ms();
    }
    g_need_render = 1;
}

/* Layered soft drop shadow: three offset rounded panels whose
 * alphas compound into a gentle falloff. */
static void draw_soft_shadow(int x, int y, int w, int h, int r) {
    if (!g_shadows) return;
    (void)r;
    /* Feathered drop shadow, but only the bands that actually peek out
     * from behind the element (right + bottom) are blended — the rest
     * would be hidden under the element itself. Three offset layers
     * compound into a soft falloff at a fraction of the pixel cost. */
    static const int offs[3][2] = { {3, 6}, {6, 10}, {9, 14} };
    static const int alphas[3] = { 52, 36, 22 };
    for (int i = 0; i < 3; i++) {
        int ox = offs[i][0], oy = offs[i][1];
        fb_blend_rect(x + w, y + oy, ox, h, COL(2, 6, 23), alphas[i]);      /* right band */
        fb_blend_rect(x + ox, y + h, w, oy, COL(2, 6, 23), alphas[i]);      /* bottom band */
    }
}

/* Frosted-glass panel: blur the backdrop, lay the tint, then a crisp
 * top highlight + bottom shade so the panel edge reads as real glass. */
static void draw_glass_panel(int x, int y, int w, int h, int r, uint32_t tint, int alpha) {
    if (g_glass) fb_blur_rect(x, y, w, h, 7);
    fb_blend_rounded(x, y, w, h, r, tint, alpha);
    if (w > 2 * r && h > 2) {
        fb_blend_rect(x + r, y, w - 2 * r, 1, COL(255, 255, 255), 56);
        fb_blend_rect(x + r, y + h - 1, w - 2 * r, 1, COL(0, 0, 0), 70);
    }
}

static int icon_u(int pct, int size) { return pct * size / 100; }

/* Detailed glyph artwork drawn inside an app icon tile. */
static void draw_app_icon_symbol(int type, int x, int y, int size) {
    int cx = x + size / 2, cy = y + size / 2;
    int th = size / 24;
    if (th < 1) th = 1;
    uint32_t white = COL(255, 255, 255);
    switch (type) {
        case APP_TERMINAL: {
            draw_line(x + icon_u(20, size), y + icon_u(30, size),
                      x + icon_u(38, size), y + icon_u(50, size), white, th + 1);
            draw_line(x + icon_u(38, size), y + icon_u(50, size),
                      x + icon_u(20, size), y + icon_u(70, size), white, th + 1);
            fb_fill_rect(x + icon_u(46, size), y + icon_u(66, size), icon_u(28, size), th * 2, white);
            break;
        }
        case APP_FILES: {
            uint32_t base = APPS[type].color;
            fb_fill_rounded(x + icon_u(13, size), y + icon_u(25, size), icon_u(74, size), icon_u(50, size), icon_u(10, size), white);
            fb_fill_rect(x + icon_u(13, size), y + icon_u(25, size), icon_u(32, size), icon_u(12, size), white);
            fb_fill_rounded(x + icon_u(13, size), y + icon_u(41, size), icon_u(74, size), icon_u(34, size), icon_u(8, size),
                            lerp_color(white, base, 30));
            fb_fill_rect(x + icon_u(24, size), y + icon_u(54, size), icon_u(26, size), th, lerp_color(base, COL(0, 0, 0), 30));
            break;
        }
        case APP_SKYAI: {
            draw_sparkle(cx, cy - icon_u(3, size), icon_u(27, size), white);
            draw_sparkle(x + icon_u(74, size), y + icon_u(26, size), icon_u(9, size), white);
            draw_sparkle(x + icon_u(24, size), y + icon_u(72, size), icon_u(7, size), white);
            break;
        }
        case APP_PAINT: {
            fb_fill_circle(cx, cy - icon_u(2, size), icon_u(26, size), white);
            fb_fill_circle(cx - icon_u(12, size), cy - icon_u(12, size), icon_u(6, size), COL(239, 68, 68));
            fb_fill_circle(cx + icon_u(11, size), cy - icon_u(11, size), icon_u(6, size), COL(59, 130, 246));
            fb_fill_circle(cx + icon_u(12, size), cy + icon_u(8, size), icon_u(6, size), COL(234, 179, 8));
            fb_fill_circle(cx - icon_u(11, size), cy + icon_u(9, size), icon_u(6, size), COL(34, 197, 94));
            fb_fill_circle(cx + icon_u(2, size), cy + icon_u(13, size), icon_u(6, size),
                           lerp_color(APPS[type].color, COL(0, 0, 0), 20));
            break;
        }
        case APP_MONITOR: {
            static const int px[6] = { 12, 30, 41, 53, 64, 84 };
            static const int py[6] = { 56, 56, 32, 74, 44, 44 };
            for (int i = 0; i < 5; i++)
                draw_line(x + icon_u(px[i], size), y + icon_u(py[i], size),
                          x + icon_u(px[i + 1], size), y + icon_u(py[i + 1], size), white, th + 1);
            for (int i = 0; i < 6; i++)
                fb_fill_circle(x + icon_u(px[i], size), y + icon_u(py[i], size), th, white);
            break;
        }
        case APP_SETTINGS: {
            static const int gear[8][2] = {{34,0},{24,24},{0,34},{-24,24},{-34,0},{-24,-24},{0,-34},{24,-24}};
            for (int i = 0; i < 8; i++) {
                int ox = gear[i][0], oy = gear[i][1];
                draw_line(cx + icon_u(ox * 55 / 100, size), cy + icon_u(oy * 55 / 100, size),
                          cx + icon_u(ox, size), cy + icon_u(oy, size), white, th + 1);
            }
            draw_circle_outline(cx, cy, icon_u(24, size), white, th + 1);
            fb_fill_circle(cx, cy, icon_u(12, size), white);
            fb_fill_circle(cx, cy, icon_u(6, size), lerp_color(APPS[type].color, COL(0, 0, 0), 25));
            break;
        }
        case APP_CALC: {
            fb_fill_rounded(x + icon_u(24, size), y + icon_u(13, size), icon_u(52, size), icon_u(74, size), icon_u(10, size), white);
            fb_fill_rounded(x + icon_u(32, size), y + icon_u(21, size), icon_u(36, size), icon_u(14, size), icon_u(4, size),
                            lerp_color(APPS[type].color, COL(0, 0, 0), 35));
            for (int r2 = 0; r2 < 3; r2++)
                for (int c2 = 0; c2 < 3; c2++) {
                    int rr = icon_u(4, size);
                    fb_fill_circle(x + icon_u(36 + c2 * 14, size), y + icon_u(48 + r2 * 13, size),
                                   rr > 0 ? rr : 1, lerp_color(APPS[type].color, COL(255, 255, 255), 45));
                }
            break;
        }
        case APP_MINES: {
            uint32_t dark = COL(15, 23, 42);
            int rr = icon_u(19, size);
            int tt = icon_u(5, size); if (tt < 2) tt = 2;
            fb_fill_rect(cx - tt / 2, cy - icon_u(33, size), tt, icon_u(66, size), dark);
            fb_fill_rect(cx - icon_u(33, size), cy - tt / 2, icon_u(66, size), tt, dark);
            fb_fill_circle(cx, cy, rr > 0 ? rr : 2, dark);
            fb_fill_circle(cx - icon_u(6, size), cy - icon_u(7, size),
                           icon_u(4, size) > 0 ? icon_u(4, size) : 1, COL(226, 232, 240));
            break;
        }
        case APP_NOTES: {
            fb_fill_rounded(x + icon_u(17, size), y + icon_u(12, size), icon_u(66, size), icon_u(76, size), icon_u(8, size), white);
            for (int r3 = 0; r3 < 4; r3++)
                fb_fill_rect(x + icon_u(30, size), y + icon_u(30 + r3 * 13, size), icon_u(44, size), th + 1,
                             lerp_color(APPS[type].color, COL(15, 23, 42), 45));
            fb_fill_rect(x + icon_u(17, size), y + icon_u(12, size), icon_u(10, size), icon_u(76, size), COL(220, 38, 38));
            break;
        }
        case APP_STORE: {
            /* shopping bag: white body, handle arc, dark dot */
            int bw2 = icon_u(34, size), bh2 = icon_u(28, size);
            fb_fill_rounded(cx - bw2 / 2, cy - bh2 / 2 + icon_u(6, size), bw2, bh2, icon_u(4, size), white);
            draw_circle_outline(cx, cy - bh2 / 2 + icon_u(5, size), icon_u(11, size), white, th);
            fb_fill_circle(cx, cy + icon_u(6, size), th + 1 < 2 ? 2 : th + 1, COL(15, 23, 42));
            break;
        }
        case APP_CLOCK: {
            draw_circle_outline(cx, cy, icon_u(28, size), white, th + 1);
            draw_line(cx, cy, cx, cy - icon_u(18, size), white, th + 1);
            draw_line(cx, cy, cx + icon_u(13, size), cy + icon_u(9, size), white, th + 1);
            fb_fill_circle(cx, cy, th + 1 < 2 ? 2 : th + 1, white);
            break;
        }
        default: { /* APP_ABOUT: info glyph */
            draw_circle_outline(cx, cy, icon_u(26, size), white, th + 1);
            fb_fill_circle(cx, cy - icon_u(12, size), th + 1 < 2 ? 2 : th + 1, white);
            fb_fill_rect(cx - th, cy - icon_u(3, size), th * 2, icon_u(19, size), white);
            break;
        }
    }
}

/* Gradient app tile with gloss; detailed symbol at desktop size,
 * monogram at chip size. */
static void draw_app_icon_tile(int x, int y, int size, int type) {
    uint32_t base = APPS[type].color;
    int r = size * 22 / 100;
    if (r < 2) r = 2;
    fb_fill_rounded_gradient(x, y, size, size, r,
                             lerp_color(base, COL(255, 255, 255), 38),
                             lerp_color(base, COL(0, 0, 0), 20));
    if (size >= 18)
        fb_blend_rect(x + r, y + size - size / 4, size - 2 * r, size / 4, COL(0, 0, 0), 16);
    if (size >= 24)
        fb_blend_rounded(x + size / 10, y + size / 8, size * 8 / 10, size / 3, r, COL(255, 255, 255), 36);
    if (size >= 18) {
        fb_blend_rect(x + r, y + 1, size - 2 * r, 1, COL(255, 255, 255), 100);
        fb_blend_rect(x + r, y + size - 2, size - 2 * r, 1, COL(0, 0, 0), 70);
    }
    if (size < 24) {
        int tw = fb_text_width(APPS[type].mono, 1);
        fb_draw_text(x + (size - tw) / 2, y + (size - 8) / 2, APPS[type].mono, COL(255, 255, 255), 1);
        return;
    }
    draw_app_icon_symbol(type, x, y, size);
}

/* sanitize + append one display line into a fixed line buffer */
static void buf_append_line(char *base, int maxlines, int linewidth, int *count, const char *s) {
    if (*count >= maxlines) {
        size_t bytes = (size_t)linewidth;
        for (int i = 0; i < maxlines - 1; i++)
            kmemcpy(base + (size_t)i * bytes, base + (size_t)(i + 1) * bytes, bytes);
        (*count)--;
    }
    char *dst = base + (size_t)(*count) * (size_t)linewidth;
    int j = 0;
    for (int i = 0; s && s[i] && j < linewidth - 1; i++) {
        char c = s[i];
        if (c == '\t') c = ' ';
        if (c < 32 || c > 126) c = ' ';
        dst[j++] = c;
    }
    dst[j] = '\0';
    (*count)++;
}

/* ── Terminal app ── */
#define TERM_MAX_LINES 220
#define TERM_LINE_W 112
static char term_lines[TERM_MAX_LINES * TERM_LINE_W];
static int term_count = 0;
static char term_input[128];
static int term_input_len = 0;

static void term_append(const char *s) {
    buf_append_line(term_lines, TERM_MAX_LINES, TERM_LINE_W, &term_count, s);
}

static void term_append_capture(const char *cap) {
    char seg[TERM_LINE_W];
    int n = 0;
    for (const char *p = cap; ; p++) {
        char c = *p;
        if (c == '\n' || c == '\0') {
            seg[n] = '\0';
            term_append(seg);
            n = 0;
            if (c == '\0') break;
        } else if (c != '\r') {
            if (n < TERM_LINE_W - 1) seg[n++] = c;
        }
    }
}

static int first_word_is(const char *line, const char *word) {
    char buf[32];
    int i = 0;
    while (*line == ' ') line++;
    while (*line && *line != ' ' && i < 31) buf[i++] = (char)(*line >= 'A' && *line <= 'Z' ? *line + 32 : *line++);
    buf[i] = '\0';
    return kstrcmp(buf, word) == 0;
}

/* ── Terminal command history (up/down recall) ── */
#define TERM_HIST_MAX 16
static char term_hist[TERM_HIST_MAX][128];
static int term_hist_count = 0;
static int term_hist_pos = -1;      /* -1 = editing the current line */
static char term_hist_stash[128] = "";
static int term_esc_state = 0;      /* serial VT100 escape-sequence state */

static void term_history_push(const char *cmd) {
    if (!cmd[0]) return;
    if (term_hist_count > 0 && kstrcmp(term_hist[term_hist_count - 1], cmd) == 0) return;
    if (term_hist_count == TERM_HIST_MAX) {
        for (int i = 1; i < TERM_HIST_MAX; i++)
            kstrcpy(term_hist[i - 1], term_hist[i]);
        term_hist_count--;
    }
    kstrcpy(term_hist[term_hist_count++], cmd);
}

static void term_history_recall(int dir, int echo) {
    if (term_hist_count == 0) return;
    if (term_hist_pos < 0) {
        kstrcpy(term_hist_stash, term_input);
        term_hist_pos = term_hist_count;
    }
    term_hist_pos += dir;
    if (term_hist_pos < 0) term_hist_pos = 0;
    if (term_hist_pos > term_hist_count) term_hist_pos = term_hist_count;
    const char *s = term_hist_pos >= term_hist_count ? term_hist_stash : term_hist[term_hist_pos];
    kstrcpy(term_input, s);
    term_input_len = (int)kstrlen(term_input);
    if (echo) serial_write(term_input);
    g_need_render = 1;
}

static int contains_ci(const char *hay, const char *needle); /* defined with Sky AI below */

static void term_submit(void) {
    char echo[160];
    kstrcpy(echo, PROMPT);
    kstrcat(echo, term_input);
    term_append(echo);

    char cmd[128];
    kstrcpy(cmd, term_input);
    term_input_len = 0;
    term_input[0] = '\0';
    term_history_push(cmd);
    term_hist_pos = -1;

    if (first_word_is(cmd, "clear")) {
        term_count = 0;
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    if (first_word_is(cmd, "exit") || first_word_is(cmd, "quit") || first_word_is(cmd, "logout")) {
        term_append("Sky Shell session restarted.");
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    if (first_word_is(cmd, "theme")) {
        char m[48];
        const char *rest = cmd + 5;
        while (*rest == ' ') rest++;
        int picked = -1;
        for (int i = 0; i < 4; i++)
            if (*rest && contains_ci(THEMES[i].name, rest)) picked = i;
        theme_idx = picked >= 0 ? picked : (theme_idx + 1) % (int)(sizeof(THEMES) / sizeof(THEMES[0]));
        g_accent = THEMES[theme_idx].accent;
        kstrcpy(m, "Wallpaper theme: ");
        kstrcat(m, THEMES[theme_idx].name);
        term_append(m);
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    if (first_word_is(cmd, "glass")) {
        g_glass = !g_glass;
        term_append(g_glass ? "Frosted glass on." : "Frosted glass off.");
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    if (first_word_is(cmd, "apps")) {
        term_append("Terminal, Files, Sky AI, Paint, Calculator, Minesweeper,");
        term_append("Notes, Clock, Sky Store, Monitor, Settings, About Sky");
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    if (first_word_is(cmd, "close")) {
        const char *rest = cmd + 5;
        while (*rest == ' ') rest++;
        int handled = 0;
        if (*rest) {
            for (int i = 0; i < APP_COUNT && !handled; i++) {
                if (contains_ci(APPS[i].name, rest)) {
                    char m[80];
                    if (g_windows[i].used) {
                        close_app(i);
                        kstrcpy(m, "Closed ");
                        kstrcat(m, APPS[i].name);
                        kstrcat(m, ".");
                    } else {
                        kstrcpy(m, APPS[i].name);
                        kstrcat(m, " is not open.");
                    }
                    term_append(m);
                    handled = 1;
                }
            }
        }
        if (!handled) term_append("No such app. Try: apps");
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    if (first_word_is(cmd, "open")) {
        const char *rest = cmd + 4;
        while (*rest == ' ') rest++;
        int launched = 0;
        if (*rest) {
            for (int i = 0; i < APP_COUNT && !launched; i++) {
                if (contains_ci(APPS[i].name, rest)) {
                    char m[80];
                    launch_app(i);
                    kstrcpy(m, "Launching ");
                    kstrcat(m, APPS[i].name);
                    kstrcat(m, "...");
                    term_append(m);
                    launched = 1;
                }
            }
        }
        if (!launched) term_append("No such app. Try: apps");
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    {
        static const struct { const char *cmd; int app; } APP_CMDS[] = {
            {"sky-terminal-app", APP_TERMINAL}, {"sky-files", APP_FILES},
            {"sky-ai-app", APP_SKYAI}, {"sky-paint", APP_PAINT},
            {"sky-calculator-app", APP_CALC}, {"sky-minesweeper", APP_MINES},
            {"sky-notes", APP_NOTES}, {"sky-clock", APP_CLOCK}, {"sky-store", APP_STORE}, {"sky-monitor", APP_MONITOR},
            {"sky-settings", APP_SETTINGS}, {"sky-about", APP_ABOUT}
        };
        for (unsigned i = 0; i < sizeof(APP_CMDS) / sizeof(APP_CMDS[0]); i++) {
            if (first_word_is(cmd, APP_CMDS[i].cmd)) {
                char m[80];
                launch_app(APP_CMDS[i].app);
                kstrcpy(m, "Launching ");
                kstrcat(m, APPS[APP_CMDS[i].app].name);
                kstrcat(m, "...");
                term_append(m);
                kprint(PROMPT);
                g_need_render = 1;
                return;
            }
        }
    }
    if (first_word_is(cmd, "ps")) {
        int any = 0;
        for (int i = 0; i < APP_COUNT; i++) {
            if (g_windows[i].used) {
                char m[64];
                kstrcpy(m, "  ");
                kstrcat(m, APPS[i].name);
                if (g_windows[i].minimized) kstrcat(m, " (minimized)");
                term_append(m);
                any = 1;
            }
        }
        if (!any) term_append("No windows open.");
        kprint(PROMPT);
        g_need_render = 1;
        return;
    }
    terminal_capture_begin();
    shell_execute(cmd);
    term_append_capture(terminal_capture_end());
    kprint(PROMPT);
    g_need_render = 1;
}

static void term_feed_char(int c, int from_serial) {
    if (c == '\r') c = '\n';
    if (c == '\n') {
        if (from_serial) serial_putc('\n');
        term_submit();
        return;
    }
    /* serial arrow keys arrive as ESC [ A/B (VT100): recall history */
    if (term_esc_state == 1) { term_esc_state = (c == '[') ? 2 : 0; return; }
    if (term_esc_state == 2) {
        term_esc_state = 0;
        if (c == 'A') term_history_recall(-1, from_serial);
        else if (c == 'B') term_history_recall(1, from_serial);
        return;
    }
    if (c == 27 && from_serial) { term_esc_state = 1; return; }
    if (c == 3) { /* Ctrl-C */
        char echo[160];
        kstrcpy(echo, PROMPT);
        kstrcat(echo, term_input);
        kstrcat(echo, "^C");
        term_append(echo);
        term_input_len = 0;
        term_input[0] = '\0';
        if (from_serial) { serial_write("^C\n"); kprint(PROMPT); }
        g_need_render = 1;
        return;
    }
    if (c == '\b' || c == 127) {
        term_hist_pos = -1;
        if (term_input_len > 0) {
            term_input_len--;
            term_input[term_input_len] = '\0';
            if (from_serial) serial_write("\b \b");
        }
        g_need_render = 1;
        return;
    }
    if (c == '\t') {
        static const char *CMDS[] = {
            "help", "echo", "ls", "clear", "exit", "skyfetch", "about",
            "uptime", "date", "time", "pwd", "whoami", "uname", "beep",
            "sky-ai", "qemu", "reboot", "shutdown",
            "sky-terminal-app", "sky-files", "sky-ai-app", "sky-paint",
            "sky-calculator-app", "sky-minesweeper", "sky-notes", "sky-clock", "sky-store",
            "sky-monitor", "sky-settings", "sky-about", "theme", "glass", "ps", "open", "close", "apps"
        };
        int n = (int)(sizeof(CMDS) / sizeof(CMDS[0]));
        int plen = term_input_len;
        if (plen > 0) {
            int idxs[32], m = 0;
            for (int i = 0; i < n && m < 32; i++) {
                int j = 0;
                while (j < plen && CMDS[i][j] && CMDS[i][j] == term_input[j]) j++;
                if (j == plen && CMDS[i][plen]) idxs[m++] = i;
            }
            if (m > 0) {
                int ext = 128;
                for (int k = 1; k < m; k++) {
                    int j = 0;
                    while (CMDS[idxs[k]][plen + j] && CMDS[idxs[k]][plen + j] == CMDS[idxs[0]][plen + j]) j++;
                    if (j < ext) ext = j;
                }
                if (m == 1) {
                    int j = 0;
                    while (CMDS[idxs[0]][plen + j]) j++;
                    ext = j;
                }
                int added = 0;
                while (added < ext && term_input_len < 127) {
                    term_input[term_input_len++] = CMDS[idxs[0]][plen + added];
                    added++;
                }
                term_input[term_input_len] = '\0';
                term_hist_pos = -1;
                if (from_serial && added > 0)
                    serial_write(term_input + plen);
                g_need_render = 1;
            }
        }
        return;
    }
    if (c < 32 || c == 27) return;
    term_hist_pos = -1;
    if (term_input_len < 127) {
        term_input[term_input_len++] = (char)c;
        term_input[term_input_len] = '\0';
        if (from_serial) serial_putc((char)c);
    }
    g_need_render = 1;
}

static void term_ensure_open(void) {
    if (!g_windows[APP_TERMINAL].used) launch_app(APP_TERMINAL);
}

static void term_init(void) {
    term_append("");
    term_append("Sky OS 1.0 (Aurora) - native desktop");
    term_append("Sky Shell inside this window. Try: help, skyfetch, ls");
    term_append("Serial console input works too. Type 'exit' to restart shell.");
    term_append("");
}

/* terminal scrollback selection */
static int term_sel_al = -1, term_sel_ac = 0, term_sel_bl = -1, term_sel_bc = 0;
static int term_dragging = 0;
static int term_sel_active(void) {
    return term_sel_al >= 0 && (term_sel_al != term_sel_bl || term_sel_ac != term_sel_bc);
}
static void term_sel_range(int *l0, int *c0, int *l1, int *c1) {
    if (term_sel_al < term_sel_bl || (term_sel_al == term_sel_bl && term_sel_ac <= term_sel_bc)) {
        *l0 = term_sel_al; *c0 = term_sel_ac; *l1 = term_sel_bl; *c1 = term_sel_bc;
    } else {
        *l0 = term_sel_bl; *c0 = term_sel_bc; *l1 = term_sel_al; *c1 = term_sel_ac;
    }
}
static int term_line_len(int line) {
    if (line < 0 || line >= term_count) return 0;
    return (int)kstrlen(&term_lines[(size_t)line * TERM_LINE_W]);
}
static void term_pos_from_xy(int mx, int my, int *oline, int *ocol) {
    Window *w = &g_windows[APP_TERMINAL];
    int cx = w->x + 2, cy = w->y + TITLE_H, chh = w->h - TITLE_H - 2;
    int maxlines = (chh - 14) / 11;
    if (maxlines < 2) maxlines = 2;
    int show = maxlines - 1;
    int start = term_count - show;
    if (start < 0) start = 0;
    int line = start + (my - (cy + 10)) / 11;
    if (line < 0) line = 0;
    if (line > term_count - 1) line = term_count - 1;
    if (line < 0) line = 0;
    int col = (mx - (cx + 12)) / 8;
    if (col < 0) col = 0;
    int ll = term_line_len(line);
    if (col > ll) col = ll;
    *oline = line;
    *ocol = col;
}
static void term_click(int mx, int my) {
    int l, c;
    term_pos_from_xy(mx, my, &l, &c);
    term_sel_al = l; term_sel_ac = c; term_sel_bl = l; term_sel_bc = c;
    term_dragging = 1;
    g_need_render = 1;
}
static void term_copy_selection(void) {
    static char buf[1024];
    int l0, c0, l1, c1, n = 0;
    term_sel_range(&l0, &c0, &l1, &c1);
    for (int l = l0; l <= l1 && n < 1023; l++) {
        const char *line = &term_lines[(size_t)l * TERM_LINE_W];
        int ll = term_line_len(l);
        int a = (l == l0) ? c0 : 0;
        int b = (l == l1) ? c1 : ll;
        if (b > ll) b = ll;
        if (a < 0) a = 0;
        if (a > b) a = b;
        for (int i = a; i < b && n < 1023; i++) buf[n++] = line[i];
        if (l < l1 && n < 1023) buf[n++] = '\n';
    }
    buf[n] = '\0';
    clipboard_copy(buf, n);
}

static void term_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    for (int gy = 0; gy < ch; gy++)
        fb_fill_rect(cx, cy + gy, cw, 1, lerp_color(COL(8, 13, 26), COL(11, 19, 38), ch > 1 ? gy * 255 / (ch - 1) : 0));
    int x = cx + 12;
    int y = cy + 10;
    int lineh = 11;
    int maxlines = (ch - 14) / lineh;
    if (maxlines < 2) return;
    int show = maxlines - 1; /* last row is the prompt line */
    int start = term_count - show;
    if (start < 0) start = 0;
    uint32_t fg = COL(226, 232, 240);
    uint32_t accent = COL(56, 189, 248);
    for (int i = start; i < term_count; i++) {
        if (term_sel_active()) {
            int l0, c0, l1, c1;
            term_sel_range(&l0, &c0, &l1, &c1);
            if (i >= l0 && i <= l1) {
                int ll = term_line_len(i);
                int a = (i == l0) ? c0 : 0;
                int b = (i == l1) ? c1 : ll;
                if (b > ll) b = ll;
                if (a < 0) a = 0;
                if (b > a) fb_fill_rect(x + a * 8, y - 1, (b - a) * 8, 11, COL(37, 99, 235));
            }
        }
        dtext(x, y, &term_lines[(size_t)i * TERM_LINE_W], fg, 1, cx, cw);
        y += lineh;
    }
    /* prompt + current input + block cursor */
    dtext(x, y, PROMPT, accent, 1, cx, cw);
    int ix = x + fb_text_width(PROMPT, 1);
    dtext(ix, y, term_input, fg, 1, cx, cw);
    int curx = ix + term_input_len * 8;
    if (g_blink && curx + 8 <= cx + cw) fb_fill_rect(curx + 1, y, 7, 9, accent);
}

/* ── Files app ── */
typedef struct { const char *name; int folder; } FEntry;
static const FEntry FILES_ROOT[] = {
    {"kernel",1},{"bootloader",1},{"drivers",1},{"system",1},{"native-apps",1},{"sky-ai",1},
    {"graphics",1},{"audio",1},{"networking",1},{"security",1},{"localization",1},{"testing",1},
    {"tools",1},{"qemu",1},{"docs",1},{"home",1}
};
static const FEntry FILES_KERNEL[] = {{"core",1},{"drivers",1},{"include",1},{"subsystems",1},{"lib",1},{"arch",1},{"Makefile",0},{"linker.ld",0}};
static const FEntry FILES_APPS[] = {{"sky-terminal-app",1},{"sky-files",1},{"sky-ai-app",1},{"sky-paint",1},{"sky-calculator-app",1},{"sky-minesweeper",1},{"sky-notes",1},{"sky-clock",1},{"sky-settings",1},{"sky-store",1}};
static const FEntry FILES_SKYAI[] = {{"core",1},{"voice",1},{"skills",1},{"nlu",1},{"vision",1},{"privacy",1},{"ui",1},{"sdk",1}};
static const FEntry FILES_GFX[] = {{"compositor",1},{"themes",1},{"icons",1},{"cursors",1},{"display-manager",1}};
static const FEntry FILES_SYS[] = {{"core-services",1},{"daemons",1},{"window-manager",1},{"login",1}};
static const FEntry FILES_DRV[] = {{"display",1},{"input",1},{"audio",1},{"network",1},{"storage",1},{"platform",1}};
static const FEntry FILES_GENERIC[] = {{"src",1},{"include",1},{"tests",1},{"docs",1},{"assets",1},{"README.md",0}};

static char files_dir[32] = "";
static int files_depth = 0;
static int files_row_y[24], files_row_h[24], files_row_idx[24], files_row_count = 0;

/* user-created entries overlaid on the static demo tree */
typedef struct { char dir[24]; char name[24]; int folder; int used; } UEntry;
static UEntry files_user[24];
static FEntry files_view[40];
static int files_sel = -1;
static int files_name_active = 0, files_name_is_folder = 1, files_name_rename = 0;
static char files_name_buf[24];
static int files_name_len = 0;
static int files_name_target = -1;
static int files_trash_view = 0;
static int files_trash_sel = -1;
static int files_pill_x = 0, files_pill_y = 0, files_pill_w = 0;
static char files_filter[32];
static int files_filter_len = 0;
static int files_filter_active = 0;
static int files_filter_x = 0, files_filter_y = 0, files_filter_w = 0;

static const FEntry *files_entries(int *out_n);

static int files_build_view(void) {
    int n = 0;
    const FEntry *base = files_entries(&n);
    int m = 0;
    for (int i = 0; i < n && m < 40; i++) files_view[m++] = base[i];
    const char *key = files_depth ? files_dir : "";
    for (int i = 0; i < 24 && m < 40; i++) {
        if (files_user[i].used == 1 && kstrcmp(files_user[i].dir, key) == 0) {
            files_view[m].name = files_user[i].name;
            files_view[m].folder = files_user[i].folder;
            m++;
        }
    }
    return m;
}
static int files_user_at(int view_idx) {
    int n = 0;
    (void)files_entries(&n);
    if (view_idx < n) return -1;
    int k = view_idx - n;
    const char *key = files_depth ? files_dir : "";
    for (int i = 0; i < 24; i++) {
        if (files_user[i].used != 1 || kstrcmp(files_user[i].dir, key) != 0) continue;
        if (k == 0) return i;
        k--;
    }
    return -1;
}
static void files_btn_rects(int cx, int cw, int *x1, int *x2, int *x3, int *x4) {
    *x4 = cx + cw - 12 - 66;
    *x3 = *x4 - 6 - 68;
    *x2 = *x3 - 6 - 76;
    *x1 = *x2 - 6 - 88;
}
static void files_name_push(char ch) {
    if (ch == '/') return;
    if (files_name_len < 23) {
        files_name_buf[files_name_len++] = ch;
        files_name_buf[files_name_len] = '\0';
    }
}
static void files_begin_input(int is_folder, int is_rename) {
    if (is_rename) {
        int u = files_sel >= 0 ? files_user_at(files_sel) : -1;
        if (u < 0) return;
        files_name_target = u;
        kstrcpy(files_name_buf, files_user[u].name);
    } else {
        files_name_target = -1;
        files_name_buf[0] = '\0';
    }
    files_name_len = (int)kstrlen(files_name_buf);
    files_name_is_folder = is_folder;
    files_name_rename = is_rename;
    files_name_active = 1;
    files_filter_active = 0;
}
static void files_input_commit(void) {
    files_name_active = 0;
    if (files_name_len == 0) return;
    if (kstrcmp(files_name_buf, "..") == 0 || kstrcmp(files_name_buf, ".") == 0) return;
    int n = files_build_view();
    for (int i = 0; i < n; i++) {
        if (files_name_rename && files_user_at(i) == files_name_target) continue;
        if (kstrcmp(files_view[i].name, files_name_buf) == 0) return;
    }
    if (files_name_rename) {
        if (files_name_target >= 0) kstrcpy(files_user[files_name_target].name, files_name_buf);
        return;
    }
    for (int i = 0; i < 24; i++) {
        if (!files_user[i].used) {
            kstrcpy(files_user[i].dir, files_depth ? files_dir : "");
            kstrcpy(files_user[i].name, files_name_buf);
            files_user[i].folder = files_name_is_folder;
            files_user[i].used = 1;
            files_sel = -1;
            int m = files_build_view();
            for (int j = 0; j < m; j++)
                if (files_user_at(j) == i) { files_sel = j; break; }
            return;
        }
    }
}
static void files_input_key(int c) {
    if (files_filter_active) {
        if (c == '\n') { files_filter_active = 0; return; }
        if (c == '\b') {
            if (files_filter_len > 0) files_filter[--files_filter_len] = '\0';
            files_sel = -1;
            return;
        }
        if (c >= 32 && c < 127 && files_filter_len < 31) {
            files_filter[files_filter_len++] = (char)c;
            files_filter[files_filter_len] = '\0';
            files_sel = -1;
        }
        return;
    }
    if (c == '\n') { files_input_commit(); return; }
    if (c == '\b') {
        if (files_name_len > 0) files_name_buf[--files_name_len] = '\0';
        return;
    }
    if (c >= 32 && c < 127) files_name_push((char)c);
}
static int files_trash_count(void) {
    int n = 0;
    for (int i = 0; i < 24; i++) if (files_user[i].used == 2) n++;
    return n;
}
static int files_trash_slot_at(int view_idx) {
    for (int i = 0; i < 24; i++) {
        if (files_user[i].used != 2) continue;
        if (view_idx == 0) return i;
        view_idx--;
    }
    return -1;
}

static const FEntry *files_entries(int *out_n) {
    const FEntry *e = FILES_GENERIC;
    int n = 6;
    if (files_depth == 0) { e = FILES_ROOT; n = 16; }
    else if (kstrcmp(files_dir, "kernel") == 0) { e = FILES_KERNEL; n = 8; }
    else if (kstrcmp(files_dir, "native-apps") == 0) { e = FILES_APPS; n = (int)(sizeof(FILES_APPS) / sizeof(FILES_APPS[0])); }
    else if (kstrcmp(files_dir, "sky-ai") == 0) { e = FILES_SKYAI; n = 8; }
    else if (kstrcmp(files_dir, "graphics") == 0) { e = FILES_GFX; n = 5; }
    else if (kstrcmp(files_dir, "system") == 0) { e = FILES_SYS; n = 4; }
    else if (kstrcmp(files_dir, "drivers") == 0) { e = FILES_DRV; n = 6; }
    if (out_n) *out_n = n;
    return e;
}

static void files_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    /* toolbar: light gradient strip with a hairline base */
    fb_fill_rounded_gradient(cx, cy, cw, 62, 6, COL(241, 245, 249), COL(203, 213, 225));
    fb_fill_rect(cx, cy + 62, cw, 1, COL(203, 213, 225));
    if (files_depth > 0) {
        /* up button + breadcrumb: Sky OS / <dir> */
        fb_fill_rounded(cx + 8, cy + 6, 22, 22, 7, COL(255, 255, 255));
        draw_line(cx + 14, cy + 16, cx + 19, cy + 11, COL(71, 85, 105), 2);
        draw_line(cx + 19, cy + 11, cx + 24, cy + 16, COL(71, 85, 105), 2);
        dtext(cx + 38, cy + 12, "Sky OS / ", COL(100, 116, 139), 1, cx, cw);
        dtext(cx + 38 + fb_text_width("Sky OS / ", 1), cy + 12, files_dir, COL(15, 23, 42), 1, cx, cw);
    } else {
        dtext(cx + 12, cy + 12, "Sky OS", COL(15, 23, 42), 1, cx, cw);
    }
    {
        int bx1, bx2, bx3, bx4;
        files_btn_rects(cx, cw, &bx1, &bx2, &bx3, &bx4);
        static const char *BLAB_N[4] = { "New Folder", "New File", "Rename", "Delete" };
        static const char *BLAB_T[4] = { "Restore", "Empty", "", "Delete" };
        const char **BLAB = files_trash_view ? BLAB_T : BLAB_N;
        static const int BWS[4] = { 88, 76, 68, 66 };
        int bxs[4];
        bxs[0] = bx1; bxs[1] = bx2; bxs[2] = bx3; bxs[3] = bx4;
        int uidx = files_sel >= 0 ? files_user_at(files_sel) : -1;
        for (int i = 0; i < 4; i++) {
            int enabled = files_trash_view ? ((i == 1) || ((i == 0 || i == 3) && files_trash_sel >= 0)) : ((i < 2) || (uidx >= 0));
            int active = !files_trash_view && files_name_active &&
                         ((i == 0 && !files_name_rename && files_name_is_folder) ||
                          (i == 1 && !files_name_rename && !files_name_is_folder) ||
                          (i == 2 && files_name_rename));
            uint32_t bg = active ? g_accent : (enabled ? COL(255, 255, 255) : COL(226, 232, 240));
            uint32_t fg = active ? COL(255, 255, 255)
                                 : (enabled ? (i == 3 ? COL(185, 28, 28) : COL(51, 65, 85))
                                            : COL(148, 163, 184));
            if (files_trash_view && i == 2) { fb_fill_rounded(bxs[i], cy + 6, BWS[i], 22, 7, COL(226, 232, 240)); continue; }
            fb_fill_rounded(bxs[i], cy + 6, BWS[i], 22, 7, bg);
            fb_draw_text(bxs[i] + (BWS[i] - fb_text_width(BLAB[i], 1)) / 2, cy + 12, BLAB[i], fg, 1);
        }
    }

    /* filter field (toolbar second row) */
    {
        files_filter_x = cx + 12;
        files_filter_y = cy + 40;
        files_filter_w = cw - 24;
        fb_fill_rounded(files_filter_x, files_filter_y, files_filter_w, 22, 8,
                        files_filter_active ? COL(255, 255, 255) : COL(230, 236, 245));
        if (files_filter[0]) {
            dtext(files_filter_x + 10, files_filter_y + 5, files_filter, COL(15, 23, 42), 1, cx, cw);
            if (files_filter_active)
                fb_fill_rect(files_filter_x + 10 + fb_text_width(files_filter, 1) + 2, files_filter_y + 5, 8, 12, g_accent);
            int xx = files_filter_x + files_filter_w - 18;
            draw_line(xx, files_filter_y + 7, xx + 8, files_filter_y + 15, COL(100, 116, 139), 2);
            draw_line(xx + 8, files_filter_y + 7, xx, files_filter_y + 15, COL(100, 116, 139), 2);
        } else {
            dtext(files_filter_x + 10, files_filter_y + 5, "Filter files...", COL(148, 163, 184), 1, cx, cw);
        }
    }

    int n;
    const FEntry *entries;
    if (files_trash_view) {
        n = 0;
        for (int i = 0; i < 24 && n < 40; i++) {
            if (files_user[i].used == 2) {
                files_view[n].name = files_user[i].name;
                files_view[n].folder = files_user[i].folder;
                n++;
            }
        }
        entries = files_view;
    } else {
        n = files_build_view();
        entries = files_view;
    }
    int eff_sel = files_sel;
    if (files_trash_view) {
        eff_sel = -1;
        int vi = 0;
        for (int i = 0; i < 24; i++) {
            if (files_user[i].used != 2) continue;
            if (i == files_trash_sel) { eff_sel = vi; break; }
            vi++;
        }
    }
    int first = (files_depth > 0 || files_trash_view) ? -1 : 0; /* -1 = ".." parent row */
    files_row_count = 0;
    int y = cy + 72;
    for (int idx = first; idx < n; idx++) {
        if (y + 30 > cy + ch - 34) break;
        if (idx >= 0 && files_filter[0] && !contains_ci(entries[idx].name, files_filter)) continue;
        int is_parent = idx < 0;
        const char *name = is_parent ? ".." : entries[idx].name;
        int folder = is_parent ? 1 : entries[idx].folder;
        /* row card: white on even rows, faint slate on odd */
        int card_y = y + 3;
        fb_fill_rounded(cx + 8, card_y, cw - 16, 24, 8,
                        idx >= 0 && idx == eff_sel ? COL(191, 219, 254) : ((files_row_count % 2) == 0 ? COL(255, 255, 255) : COL(241, 245, 249)));
        fb_fill_rect(cx + 16, card_y + 23, cw - 32, 1, COL(226, 232, 240));
        if (folder) {
            /* folder glyph: amber tab + gradient body */
            fb_fill_rounded(cx + 15, card_y + 5, 10, 6, 2, COL(217, 119, 6));
            fb_fill_rounded_gradient(cx + 14, card_y + 8, 22, 13, 3, COL(251, 191, 36), COL(245, 158, 11));
            fb_fill_rect(cx + 17, card_y + 11, 16, 2, COL(255, 255, 255));
        } else {
            /* file glyph: white page, folded corner, text lines */
            fb_fill_rounded(cx + 16, card_y + 4, 18, 16, 2, COL(203, 213, 225));
            fb_fill_rounded(cx + 17, card_y + 5, 16, 14, 2, COL(255, 255, 255));
            fb_fill_rect(cx + 27, card_y + 5, 6, 5, COL(148, 163, 184));
            fb_fill_rect(cx + 20, card_y + 11, 10, 2, COL(148, 163, 184));
            fb_fill_rect(cx + 20, card_y + 15, 7, 2, COL(148, 163, 184));
        }
        dtext(cx + 46, card_y + 8, name, idx >= 0 && idx == eff_sel ? COL(30, 64, 175) : COL(15, 23, 42), 1, cx, cw);
        /* kind pill, right-aligned */
        const char *kind = folder ? "Folder" : "File";
        int kw = fb_text_width(kind, 1);
        int kx = cx + cw - 18 - kw - 14;
        fb_fill_rounded(kx, card_y + 5, kw + 14, 14, 7,
                        folder ? COL(254, 243, 199) : COL(241, 245, 249));
        fb_draw_text(kx + 7, card_y + 8, kind, folder ? COL(146, 64, 14) : COL(100, 116, 139), 1);
        if (files_row_count < 24) {
            files_row_y[files_row_count] = y;
            files_row_h[files_row_count] = 30;
            files_row_idx[files_row_count] = idx;
            files_row_count++;
        }
        y += 30;
    }
    int shown = n;
    if (files_filter[0]) {
        shown = 0;
        for (int i = 0; i < n; i++)
            if (contains_ci(entries[i].name, files_filter)) shown++;
    }
    /* status / name-input strip */
    {
        int sy2 = cy + ch - 28;
        fb_fill_rounded(cx + 6, sy2, cw - 12, 22, 8, COL(241, 245, 249));
        fb_fill_rect(cx + 10, sy2, cw - 20, 1, COL(203, 213, 225));
        if (files_name_active) {
            const char *lab = files_name_rename ? "Rename to:"
                              : (files_name_is_folder ? "New folder:" : "New file:");
            dtext(cx + 14, sy2 + 6, lab, COL(71, 85, 105), 1, cx, cw);
            int txp = cx + 14 + fb_text_width(lab, 1) + 8;
            dtext(txp, sy2 + 6, files_name_buf, COL(15, 23, 42), 1, cx, cw);
            fb_fill_rect(txp + fb_text_width(files_name_buf, 1) + 2, sy2 + 5, 8, 12, g_accent);
        } else {
            char stb[64];
            char nb2[12];
            if (files_trash_view) {
                kstrcpy(stb, "Trash  -  ");
                fmt_u32(nb2, (unsigned)(files_filter[0] ? shown : n));
                kstrcat(stb, nb2);
                if (files_filter[0]) { kstrcat(stb, " of "); fmt_u32(nb2, (unsigned)n); kstrcat(stb, nb2); }
                kstrcat(stb, n == 1 ? " item" : " items");
            } else {
                kstrcpy(stb, "Sky OS");
                if (files_depth > 0) { kstrcat(stb, " / "); kstrcat(stb, files_dir); }
                kstrcat(stb, "  -  ");
                fmt_u32(nb2, (unsigned)(files_filter[0] ? shown : n));
                kstrcat(stb, nb2);
                if (files_filter[0]) { kstrcat(stb, " of "); fmt_u32(nb2, (unsigned)n); kstrcat(stb, nb2); }
                kstrcat(stb, n == 1 ? " item" : " items");
            }
            dtext(cx + 14, sy2 + 6, stb, COL(100, 116, 139), 1, cx, cw);
            {
                char plb[24];
                if (files_trash_view) kstrcpy(plb, "< Files");
                else {
                    kstrcpy(plb, "Trash (");
                    fmt_u32(nb2, (unsigned)files_trash_count());
                    kstrcat(plb, nb2);
                    kstrcat(plb, ")");
                }
                int pw2 = fb_text_width(plb, 1) + 18;
                files_pill_x = cx + cw - 12 - pw2;
                files_pill_y = sy2 + 3;
                files_pill_w = pw2;
                fb_fill_rounded(files_pill_x, files_pill_y, pw2, 16, 8, COL(203, 213, 225));
                fb_draw_text(files_pill_x + 9, sy2 + 7, plb, COL(30, 41, 59), 1);
                if (!files_trash_view && files_sel >= 0 && files_user_at(files_sel) >= 0)
                    dtext(files_pill_x - 10 - fb_text_width("your file", 1), sy2 + 6,
                          "your file", COL(100, 116, 139), 1, cx, cw);
            }
        }
    }
}

static void files_click(int mx, int my) {
    Window *w = &g_windows[APP_FILES];
    int cx = w->x + 2, cy = w->y + TITLE_H, cw = w->w - 4;
    if (point_in(mx, my, files_pill_x, files_pill_y, files_pill_w, 16)) {
        files_trash_view = !files_trash_view;
        files_trash_sel = -1;
        files_name_active = 0;
        files_filter_active = 0;
        g_need_render = 1;
        return;
    }
    if (point_in(mx, my, files_filter_x, files_filter_y, files_filter_w, 22)) {
        if (files_filter[0] && mx >= files_filter_x + files_filter_w - 24) {
            files_filter[0] = '\0';
            files_filter_len = 0;
            files_sel = -1;
        } else {
            files_filter_active = 1;
            files_name_active = 0;
        }
        g_need_render = 1;
        return;
    }
    files_filter_active = 0;
    int bx1, bx2, bx3, bx4;
    files_btn_rects(cx, cw, &bx1, &bx2, &bx3, &bx4);
    int by = cy + 6, bh = 22;
    if (point_in(mx, my, bx1, by, 88, bh) || point_in(mx, my, bx2, by, 76, bh) ||
        point_in(mx, my, bx3, by, 68, bh) || point_in(mx, my, bx4, by, 66, bh)) {
        if (files_name_active) { files_name_active = 0; g_need_render = 1; return; }
        if (files_trash_view) {
            if (point_in(mx, my, bx1, by, 88, bh)) {
                if (files_trash_sel >= 0) { files_user[files_trash_sel].used = 1; files_trash_sel = -1; }
            } else if (point_in(mx, my, bx2, by, 76, bh)) {
                for (int i = 0; i < 24; i++) if (files_user[i].used == 2) files_user[i].used = 0;
                files_trash_sel = -1;
            } else if (point_in(mx, my, bx4, by, 66, bh)) {
                if (files_trash_sel >= 0) { files_user[files_trash_sel].used = 0; files_trash_sel = -1; }
            }
        } else if (point_in(mx, my, bx1, by, 88, bh)) files_begin_input(1, 0);
        else if (point_in(mx, my, bx2, by, 76, bh)) files_begin_input(0, 0);
        else if (point_in(mx, my, bx3, by, 68, bh)) files_begin_input(0, 1);
        else {
            int u = files_sel >= 0 ? files_user_at(files_sel) : -1;
            if (u >= 0) { files_user[u].used = 2; files_sel = -1; }
        }
        g_need_render = 1;
        return;
    }
    if (files_name_active) return;
    /* up button (toolbar, only shown below the root) */
    if (files_depth > 0 && point_in(mx, my, cx + 8, cy + 6, 22, 22)) {
        files_depth = 0;
        files_dir[0] = '\0';
        files_sel = -1;
        g_need_render = 1;
        return;
    }
    /* rows span the full content width: click selects, click again opens */
    for (int i = 0; i < files_row_count; i++) {
        if (my >= files_row_y[i] && my < files_row_y[i] + files_row_h[i]) {
            int idx = files_row_idx[i];
            if (idx < 0) {
                if (files_trash_view) { files_trash_view = 0; files_trash_sel = -1; }
                else {
                    files_depth = 0;
                    files_dir[0] = '\0';
                    files_sel = -1;
                }
            } else if (files_trash_view) {
                int slot = files_trash_slot_at(idx);
                files_trash_sel = (files_trash_sel == slot) ? -1 : slot;
            } else {
                int n = files_build_view();
                if (idx < n && files_view[idx].folder && files_sel == idx) {
                    if (kstrcmp(files_view[idx].name, "sky-store") == 0) {
                        files_sel = -1;
                        launch_app(APP_STORE);
                        g_need_render = 1;
                        return;
                    }
                    kstrcpy(files_dir, files_view[idx].name);
                    files_depth = 1;
                    files_sel = -1;
                } else {
                    files_sel = idx;
                }
            }
            g_need_render = 1;
            return;
        }
    }
}

/* ── Sky AI app ── */
#define AI_MAX_LINES 90
#define AI_LINE_W 104
static char ai_lines[AI_MAX_LINES * AI_LINE_W];
static int ai_count = 0;
static char ai_input[128];
static int ai_input_len = 0;

static void ai_append(const char *s) {
    buf_append_line(ai_lines, AI_MAX_LINES, AI_LINE_W, &ai_count, s);
}

static void ai_reply(const char *s) {
    char buf[AI_LINE_W];
    kstrcpy(buf, "Sky AI: ");
    kstrcat(buf, s);
    ai_append(buf);
}

static int contains_ci(const char *hay, const char *needle) {
    char h[160], nd[64];
    int i = 0;
    while (hay[i] && i < 159) { char c = hay[i]; h[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); i++; }
    h[i] = '\0';
    i = 0;
    while (needle[i] && i < 63) { char c = needle[i]; nd[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); i++; }
    nd[i] = '\0';
    int nl = (int)kstrlen(nd);
    if (nl == 0) return 1;
    for (int s = 0; h[s]; s++) {
        int ok = 1;
        for (int j = 0; j < nl; j++) if (h[s + j] != nd[j]) { ok = 0; break; }
        if (ok) return 1;
    }
    return 0;
}

/* Run a shell command through the capture hook; append up to
 * maxlines of its output (optionally prefixed) to the AI chat. */
static void ai_exec_capture(const char *cmdline, const char *prefix, int maxlines) {
    char cmd[128];
    kstrcpy(cmd, cmdline);
    terminal_capture_begin();
    shell_execute(cmd);
    const char *cap = terminal_capture_end();
    char seg[AI_LINE_W];
    int n = 0, added = 0;
    for (const char *p = cap; ; p++) {
        char c = *p;
        if (c == '\n' || c == '\0') {
            seg[n] = '\0';
            if (added < maxlines) {
                char line[AI_LINE_W];
                line[0] = '\0';
                if (prefix) kstrcat(line, prefix);
                /* seg + line may overflow AI_LINE_W; append seg only if short */
                if ((int)kstrlen(line) + (int)kstrlen(seg) < AI_LINE_W) kstrcat(line, seg);
                else kstrcpy(line, seg);
                ai_append(line);
                added++;
            }
            n = 0;
            if (c == '\0') break;
        } else if (c != '\r') {
            if (n < AI_LINE_W - 1) seg[n++] = c;
        }
    }
}

static void ai_submit(void) {
    char user[AI_LINE_W];
    kstrcpy(user, "You: ");
    kstrcat(user, ai_input);
    ai_append(user);

    char text[128];
    kstrcpy(text, ai_input);
    ai_input_len = 0;
    ai_input[0] = '\0';

    if (contains_ci(text, "open terminal")) { launch_app(APP_TERMINAL); ai_reply("Opening the Terminal."); }
    else if (contains_ci(text, "open files")) { launch_app(APP_FILES); ai_reply("Opening Files - SkyFS is mounted."); }
    else if (contains_ci(text, "open paint")) { launch_app(APP_PAINT); ai_reply("Opening Paint. Draw with the mouse!"); }
    else if (contains_ci(text, "open settings")) { launch_app(APP_SETTINGS); ai_reply("Opening Settings."); }
    else if (contains_ci(text, "open monitor") || contains_ci(text, "open system monitor")) { launch_app(APP_MONITOR); ai_reply("Opening the System Monitor."); }
    else if (contains_ci(text, "open calculator")) { launch_app(APP_CALC); ai_reply("Opening Calculator."); }
    else if (contains_ci(text, "open minesweeper") || contains_ci(text, "play minesweeper")) { launch_app(APP_MINES); ai_reply("Opening Minesweeper. Left-click to reveal, right-click to flag!"); }
    else if (contains_ci(text, "open notes")) { launch_app(APP_NOTES); ai_reply("Opening Notes. Start typing!"); }
    else if (contains_ci(text, "open clock") || contains_ci(text, "stopwatch")) { launch_app(APP_CLOCK); ai_reply("Opening Clock. Space starts and stops the stopwatch."); }
    else if (contains_ci(text, "open store")) { launch_app(APP_STORE); ai_reply("Opening Sky Store. Tap GET to install, then OPEN to launch."); }
    else if (contains_ci(text, "open about")) { launch_app(APP_ABOUT); ai_reply("Opening About Sky OS."); }
    else if (contains_ci(text, "open sky ai")) { ai_reply("I'm right here. Ask me anything - try \"help\"."); }
    else if (contains_ci(text, "wallpaper") || contains_ci(text, "theme")) {
        int picked = -1;
        for (int i = 0; i < 4; i++)
            if (contains_ci(text, THEMES[i].name)) picked = i;
        theme_idx = picked >= 0 ? picked : (theme_idx + 1) % (int)(sizeof(THEMES) / sizeof(THEMES[0]));
        g_accent = THEMES[theme_idx].accent;
        g_need_render = 1;
        if (picked >= 0) {
            char msg[64];
            kstrcpy(msg, "Theme set to ");
            kstrcat(msg, THEMES[theme_idx].name);
            kstrcat(msg, ".");
            ai_reply(msg);
        } else ai_reply("Next wallpaper, coming right up!");
    }
    else if (contains_ci(text, "glass") || contains_ci(text, "frosted") || contains_ci(text, "transparent")) {
        g_glass = !g_glass;
        g_need_render = 1;
        ai_reply(g_glass ? "Frosted glass on - blur away." : "Frosted glass off - flat panels.");
    }
    else if (contains_ci(text, "who are you") || contains_ci(text, "your name")) {
        ai_reply("I'm Sky AI, the native assistant inside Sky OS 1.0 - no cloud, just kernel.");
    }
    else if (contains_ci(text, "coin")) {
        ai_reply((timer_uptime_ms() >> 12) & 1 ? "Flipping... it's Heads!" : "Flipping... it's Tails!");
    }
    else if (contains_ci(text, "dice") || contains_ci(text, "roll")) {
        char nb[12];
        char msg[64];
        fmt_u32(nb, (unsigned)(((timer_uptime_ms() * 2654435761u) >> 9) % 6 + 1));
        kstrcpy(msg, "Rolling... you got a ");
        kstrcat(msg, nb);
        kstrcat(msg, "!");
        ai_reply(msg);
    }
    else if (contains_ci(text, "how many apps")) {
        char nb[12];
        char msg[64];
        fmt_u32(nb, (unsigned)APP_COUNT);
        kstrcpy(msg, "I count ");
        kstrcat(msg, nb);
        kstrcat(msg, " apps on this desktop.");
        ai_reply(msg);
    }
    else if (contains_ci(text, "shutdown") || contains_ci(text, "power off")) {
        ai_reply("Shutting down Sky OS. Goodbye!");
        kprint("Sky AI: shutting down on request.\n");
        g_need_render = 1;
        char cmd[16]; kstrcpy(cmd, "shutdown");
        shell_execute(cmd); /* powers off via the QEMU port; may not return */
    }
    else if (contains_ci(text, "reboot") || contains_ci(text, "restart the machine")) {
        ai_reply("Rebooting Sky OS now.");
        g_need_render = 1;
        char cmd[16]; kstrcpy(cmd, "reboot");
        shell_execute(cmd);
    }
    else if (text[0] == 'r' && text[1] == 'u' && text[2] == 'n' && text[3] == ' ') {
        const char *rest = text + 4;
        while (*rest == ' ') rest++;
        ai_reply("Running that in the Sky Shell:");
        ai_exec_capture(rest, "  ", 12);
    }
    else if (contains_ci(text, "skyfetch") || contains_ci(text, "system info") || contains_ci(text, "about this os")) {
        ai_exec_capture("skyfetch", "", 9);
    }
    else if (contains_ci(text, "time") || contains_ci(text, "date")) {
        ai_reply("Checking the real-time clock...");
        ai_exec_capture("date", "Sky AI: ", 1);
    }
    else if (contains_ci(text, "uptime")) {
        ai_exec_capture("uptime", "Sky AI: ", 1);
    }
    else if (first_word_is(text, "hello") || first_word_is(text, "hi") || contains_ci(text, "hey sky")) {
        ai_reply("Hello! I'm Sky AI, running natively in your OS.");
        ai_reply("Ask me to open apps, tell the time, or run a command.");
    }
    else if (contains_ci(text, "help")) {
        ai_reply("Try: 'open paint', 'what time is it?', 'joke', 'glass'.");
        ai_reply("Or prefix any shell command with 'run ' - e.g. 'run ls'.");
    }
    else if (contains_ci(text, "thank")) {
        ai_reply("You're welcome! Anything else?");
    }
    else if (contains_ci(text, "joke")) {
        static const char *JOKES[3] = {
            "Why did the kernel panic at the party? It had too many interrupts.",
            "There are only 10 types of people: those who understand binary and those who don't.",
            "I told the CPU to chill. Now it runs at half speed, but it is much cooler."
        };
        static int joke_n = 0;
        ai_reply(JOKES[joke_n++ % 3]);
    }
    else if (contains_ci(text, "close all") || contains_ci(text, "close everything")) {
        int n = 0;
        for (int i = 0; i < APP_COUNT; i++) {
            if (g_windows[i].used && i != APP_SKYAI) { close_app(i); n++; }
        }
        char nb[12];
        char msg[64];
        fmt_u32(nb, (unsigned)n);
        kstrcpy(msg, "Closed ");
        kstrcat(msg, nb);
        kstrcat(msg, n == 1 ? " window. I'm still here!" : " windows. I'm still here!");
        ai_reply(msg);
    }
    else if (contains_ci(text, "close")) {
        const char *rest = 0;
        for (int i = 0; text[i]; i++) {
            char a = text[i], b = text[i + 1], c = text[i + 2], d = text[i + 3], e = text[i + 4];
            if ((a == 'c' || a == 'C') && (b == 'l' || b == 'L') && (c == 'o' || c == 'O') &&
                (d == 's' || d == 'S') && (e == 'e' || e == 'E')) { rest = text + i + 5; break; }
        }
        int done = 0;
        if (rest) {
            while (*rest == ' ') rest++;
            for (int i = 0; i < APP_COUNT && !done; i++) {
                if (*rest && contains_ci(APPS[i].name, rest)) {
                    char msg[64];
                    if (g_windows[i].used) {
                        close_app(i);
                        kstrcpy(msg, "Closed ");
                        kstrcat(msg, APPS[i].name);
                        kstrcat(msg, ".");
                    } else {
                        kstrcpy(msg, APPS[i].name);
                        kstrcat(msg, " isn't open right now.");
                    }
                    ai_reply(msg);
                    done = 1;
                }
            }
        }
        if (!done) ai_reply("I don't have an app by that name. Try 'close paint'.");
    }
    else if (contains_ci(text, "open")) {
        const char *rest = 0;
        for (int i = 0; text[i]; i++) {
            char a = text[i], b = text[i + 1], c = text[i + 2], d = text[i + 3];
            if ((a == 'o' || a == 'O') && (b == 'p' || b == 'P') &&
                (c == 'e' || c == 'E') && (d == 'n' || d == 'N')) { rest = text + i + 4; break; }
        }
        int done = 0;
        if (rest) {
            while (*rest == ' ') rest++;
            for (int i = 0; i < APP_COUNT && !done; i++) {
                if (*rest && contains_ci(APPS[i].name, rest)) {
                    char msg[64];
                    launch_app(i);
                    kstrcpy(msg, "Opening ");
                    kstrcat(msg, APPS[i].name);
                    kstrcat(msg, ".");
                    ai_reply(msg);
                    done = 1;
                }
            }
        }
        if (!done) ai_reply("I don't have an app by that name. Try 'open paint'.");
    }
    else {
        ai_reply("I can open apps, check the time, show system info,");
        ai_reply("or run shell commands with 'run '. Try 'help'.");
    }
    if (ai_count > 0) g_need_render = 1;
}

static void ai_feed_char(int c) {
    if (c == '\r') c = '\n';
    if (c == '\n') { ai_submit(); return; }
    if (c == '\b' || c == 127) {
        if (ai_input_len > 0) { ai_input_len--; ai_input[ai_input_len] = '\0'; }
        g_need_render = 1;
        return;
    }
    if (c < 32 || c == 27) return;
    if (ai_input_len < 127) {
        ai_input[ai_input_len++] = (char)c;
        ai_input[ai_input_len] = '\0';
    }
    g_need_render = 1;
}

static void ai_init(void) {
    ai_append("Sky AI: Hello! I'm Sky AI, the assistant built into Sky OS.");
    ai_append("Sky AI: Ask me to open apps, tell the time, or 'run ls'.");
    ai_append("");
}

static void ai_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    int input_h = 40;
    int pitch = 26;
    int maxlines = (ch - input_h - 28) / pitch;
    if (maxlines < 1) maxlines = 1;
    int start = ai_count - maxlines;
    if (start < 0) start = 0;
    int y = cy + 14;
    for (int i = start; i < ai_count; i++) {
        const char *line = &ai_lines[(size_t)i * AI_LINE_W];
        int is_user = line[0] == 'Y' && line[1] == 'o' && line[2] == 'u' && line[3] == ':';
        int is_ai = line[0] == 'S' && line[1] == 'k' && line[2] == 'y' && line[6] == ':';
        const char *text = line;
        if (is_user) text = line + 4;
        else if (is_ai) text = line + 8;
        while (*text == ' ') text++;
        if (text[0] != '\0') {
            /* truncate to the bubble budget, with an ellipsis */
            char buf[AI_LINE_W];
            int maxw = cw - 120;
            if (maxw < 40) maxw = 40;
            int n = 0;
            while (text[n] && n < AI_LINE_W - 2 && (n + 1) * 8 <= maxw) { buf[n] = text[n]; n++; }
            if (text[n] != '\0' && n > 1) { buf[n - 1] = '.'; buf[n] = '.'; n++; }
            buf[n] = '\0';
            int tw = fb_text_width(buf, 1);
            int bh = 20;
            if (is_user) {
                /* right-aligned accent gradient bubble */
                int bx = cx + cw - 14 - tw - 20;
                fb_fill_rounded_gradient(bx, y, tw + 20, bh, 10,
                                         lerp_color(g_accent, COL(255, 255, 255), 28),
                                         lerp_color(g_accent, COL(0, 0, 0), 12));
                fb_draw_text(bx + 10, y + 6, buf, COL(255, 255, 255), 1);
            } else if (is_ai) {
                /* sparkle avatar + white bubble with a hairline base */
                draw_sparkle(cx + 22, y + 10, 8, g_accent);
                int bx = cx + 38;
                fb_fill_rounded(bx, y, tw + 20, bh, 10, COL(255, 255, 255));
                fb_fill_rect(bx + 10, y + bh - 1, tw, 1, COL(226, 232, 240));
                fb_draw_text(bx + 10, y + 6, buf, COL(15, 23, 42), 1);
            } else {
                draw_text_centered(cx + cw / 2, y + 6, buf, COL(100, 116, 139), 1);
            }
        }
        y += pitch;
    }
    /* input pill with a soft shadow edge and a send sparkle */
    int iy = cy + ch - input_h - 10;
    fb_fill_rounded(cx + 12, iy + 3, cw - 24, input_h - 2, 14, COL(203, 213, 225));
    fb_fill_rounded(cx + 12, iy, cw - 24, input_h - 8, 14, COL(255, 255, 255));
    fb_fill_rounded(cx + 12, iy, cw - 24, 3, 1, g_accent);
    draw_sparkle(cx + cw - 36, iy + 16, 7, g_accent);
    if (ai_input_len == 0) {
        dtext(cx + 22, iy + 11, "Ask Sky AI... (Enter to send)", COL(148, 163, 184), 1, cx, cw);
    } else {
        dtext(cx + 22, iy + 11, ai_input, COL(15, 23, 42), 1, cx, cw);
        int curx = cx + 22 + ai_input_len * 8;
        if (g_blink && curx + 8 <= cx + cw - 52) fb_fill_rect(curx + 1, iy + 10, 7, 11, g_accent);
    }
}

/* ── Paint app ── */
#define PAINT_W 560
#define PAINT_H 320
/* Canvas pixels are stored as palette indices (0 = paper, 1..10 =
 * PAINT_COLORS), NOT 32-bit colours: the kernel's BSS must end below
 * 0x9FC00 (plain RAM -- everything above is VGA aperture / BIOS ROM),
 * and a uint32 canvas alone would blow that budget by ~0.5 MB. */
static uint8_t paint_canvas[PAINT_W * PAINT_H];
static int paint_ready = 0;
static uint32_t paint_color = COL(15, 23, 42);
static int paint_brush = 3;
static int paint_tool = 0;   /* 0 brush, 1 fill, 2 line, 3 rect, 4 ellipse */
static int paint_shape_active = 0;
static int paint_shape_x0 = 0, paint_shape_y0 = 0, paint_shape_x1 = 0, paint_shape_y1 = 0;
static int paint_selected = 0;
static int paint_drawing = 0;
static int paint_last_valid = 0;
static int paint_last_x = 0;
static int paint_last_y = 0;
/* multi-level undo/redo: journals of (offset | old_value << 24) per changed
 * pixel, grouped into strokes by a 0xFFFFFFFF marker (canvas offsets are
 * < 2^24, so the marker can never be a real entry). */
#define PAINT_JOURNAL_MAX 8192
#define PAINT_REDO_MAX 4096
#define PAINT_MARKER 0xFFFFFFFFu
static uint32_t paint_journal[PAINT_JOURNAL_MAX];
static int paint_journal_n = 0;      /* undo stack depth (markers + entries) */
static uint32_t paint_redo[PAINT_REDO_MAX];
static int paint_redo_n = 0;
static int paint_journal_active = 0; /* a stroke is being journalled */
static int paint_journal_over = 0;   /* current stroke overflowed the journal */
static int paint_can_undo(void) {
    return paint_journal_n > 0 && paint_journal[paint_journal_n - 1] != PAINT_MARKER;
}
static int paint_can_redo(void) {
    return paint_redo_n > 0 && paint_redo[paint_redo_n - 1] != PAINT_MARKER;
}
static void paint_journal_begin(void) {
    paint_redo_n = 0;                /* a fresh edit kills the redo stack */
    paint_journal_over = 0;
    if (paint_journal_n < PAINT_JOURNAL_MAX) {
        paint_journal[paint_journal_n++] = PAINT_MARKER;
        paint_journal_active = 1;
    } else paint_journal_active = 0;
}
static void paint_journal_end(void) {
    if (!paint_journal_active && !paint_journal_over) return;
    if (paint_journal_over) {
        /* drop the partial stroke back to its marker */
        while (paint_journal_n > 0 && paint_journal[paint_journal_n - 1] != PAINT_MARKER)
            paint_journal_n--;
        if (paint_journal_n > 0) paint_journal_n--;   /* pop the marker */
    } else if (paint_journal_n > 0 && paint_journal[paint_journal_n - 1] == PAINT_MARKER) {
        paint_journal_n--;           /* empty stroke: pop its marker */
    }
    paint_journal_active = 0;
    paint_journal_over = 0;
}
static void paint_journal_invalidate(void) {
    paint_journal_n = 0;
    paint_redo_n = 0;
    paint_journal_active = 0;
    paint_journal_over = 0;
}
static void paint_undo(void) {
    if (!paint_can_undo()) { ui_beep(180, 80); return; }
    int k = 0;
    while (paint_journal_n - 1 - k >= 0 && paint_journal[paint_journal_n - 1 - k] != PAINT_MARKER) k++;
    int save_redo = paint_redo_n;
    if (paint_redo_n + 1 + k <= PAINT_REDO_MAX) paint_redo[paint_redo_n++] = PAINT_MARKER;
    else { paint_redo_n = 0; save_redo = -1; }   /* stroke too big to redo: drop redo history */
    for (int i = 0; i < k; i++) {
        uint32_t j = paint_journal[--paint_journal_n];
        uint32_t off = j & 0xFFFFFFu;
        if (save_redo >= 0) paint_redo[paint_redo_n++] = off | ((uint32_t)paint_canvas[off] << 24);
        paint_canvas[off] = (uint8_t)(j >> 24);
    }
    paint_journal_n--;               /* pop the marker */
    ui_beep(660, 60);
    g_need_render = 1;
}
static void paint_redo_fn(void) {
    if (!paint_can_redo()) { ui_beep(180, 80); return; }
    int k = 0;
    while (paint_redo_n - 1 - k >= 0 && paint_redo[paint_redo_n - 1 - k] != PAINT_MARKER) k++;
    if (paint_journal_n + 1 + k > PAINT_JOURNAL_MAX) { ui_beep(180, 80); return; }
    paint_journal[paint_journal_n++] = PAINT_MARKER;
    for (int i = 0; i < k; i++) {
        uint32_t j = paint_redo[--paint_redo_n];
        uint32_t off = j & 0xFFFFFFu;
        paint_journal[paint_journal_n++] = off | ((uint32_t)paint_canvas[off] << 24);
        paint_canvas[off] = (uint8_t)(j >> 24);
    }
    paint_redo_n--;                  /* pop the marker */
    ui_beep(880, 60);
    g_need_render = 1;
}

static const uint32_t PAINT_COLORS[10] = {
    COL(15, 23, 42), COL(220, 38, 38), COL(234, 88, 12), COL(217, 119, 6), COL(22, 163, 74),
    COL(13, 148, 136), COL(2, 132, 199), COL(37, 99, 235), COL(124, 58, 237), COL(219, 39, 119)
};
static const int PAINT_SIZES[3] = { 2, 4, 7 };

static uint32_t paint_index_color(uint8_t idx) {
    return idx == 0 ? COL(250, 250, 252) : PAINT_COLORS[idx - 1];
}

static uint8_t paint_color_index(uint32_t c) {
    if (c == COL(250, 250, 252)) return 0;
    for (int i = 0; i < 10; i++)
        if (PAINT_COLORS[i] == c) return (uint8_t)(i + 1);
    return 1;   /* unreachable: paint_color only takes palette values */
}

static void paint_ensure(void) {
    if (paint_ready) return;
    for (int i = 0; i < PAINT_W * PAINT_H; i++) paint_canvas[i] = 0;   /* 0 = paper */
    paint_ready = 1;
}

static void paint_canvas_origin(Window *w, int *ox, int *oy) {
    *ox = w->x + 18;
    *oy = w->y + TITLE_H + 88;
}

static void paint_palette_rect(Window *w, int i, int *x, int *y) {
    *x = w->x + 16 + i * 34;
    *y = w->y + TITLE_H + 12;
}

static void paint_size_center(Window *w, int i, int *x, int *y) {
    *x = w->x + w->w - 316 + i * 52;
    *y = w->y + TITLE_H + 25;
}

static void paint_stamp_canvas(int px, int py) {
    /* stamp into canvas buffer only (used while full-rendering) */
    int r = paint_brush;
    uint8_t idx = paint_color_index(paint_color);
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy > r * r) continue;
            int x = px + dx, y = py + dy;
            if (x < 0 || y < 0 || x >= PAINT_W || y >= PAINT_H) continue;
            {
                uint32_t off = (uint32_t)(y * PAINT_W + x);
                uint8_t oldv = paint_canvas[off];
                if (oldv != idx) {
                    if (paint_journal_active) {
                        if (paint_journal_n < PAINT_JOURNAL_MAX) paint_journal[paint_journal_n++] = off | ((uint32_t)oldv << 24);
                        else { paint_journal_active = 0; paint_journal_over = 1; }
                    }
                    paint_canvas[off] = idx;
                }
            }
        }
}

/* Parabolic sine in 1/64ths over a 256-step turn: each quadrant is
 * r*(128-r)/64 (mirrored on odd quadrants), which is C1-smooth at the
 * joins — ellipse outlines come out round, no libm needed. */
static int paint_sin64(int ph) {
    ph &= 255;
    int q = ph >> 6, rr = ph & 63;
    int base = (q & 1) ? (64 - rr) * (64 + rr) / 64 : rr * (128 - rr) / 64;
    return (q & 2) ? -base : base;
}
static int paint_cos64(int ph) { return paint_sin64(ph + 64); }

static void paint_shape_segment(int x0, int y0, int x1, int y1) {
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps < 1) steps = 1;
    for (int i = 0; i <= steps; i++)
        paint_stamp_canvas(x0 + dx * i / steps, y0 + dy * i / steps);
}

/* Rasterise the dragged shape into the canvas (on mouse release). */
static void paint_shape_commit(void) {
    if (!paint_shape_active) return;
    paint_shape_active = 0;
    int x0 = paint_shape_x0, y0 = paint_shape_y0, x1 = paint_shape_x1, y1 = paint_shape_y1;
    if (paint_tool == 2) {
        paint_shape_segment(x0, y0, x1, y1);
    } else if (paint_tool == 3) {
        int xa = x0 < x1 ? x0 : x1, xb = x0 < x1 ? x1 : x0;
        int ya = y0 < y1 ? y0 : y1, yb = y0 < y1 ? y1 : y0;
        paint_shape_segment(xa, ya, xb, ya);
        paint_shape_segment(xb, ya, xb, yb);
        paint_shape_segment(xb, yb, xa, yb);
        paint_shape_segment(xa, yb, xa, ya);
    } else if (paint_tool == 4) {
        int cxp = (x0 + x1) / 2, cyp = (y0 + y1) / 2;
        int rx = (x1 > x0 ? x1 - x0 : x0 - x1) / 2;
        int ry = (y1 > y0 ? y1 - y0 : y0 - y1) / 2;
        int steps = 24 + 2 * (rx + ry);
        int pxp = cxp + rx, pyp = cyp;
        for (int i = 1; i <= steps; i++) {
            int ph = i * 256 / steps;
            int sxp = cxp + rx * paint_cos64(ph) / 64;
            int syp = cyp + ry * paint_sin64(ph) / 64;
            paint_shape_segment(pxp, pyp, sxp, syp);
            pxp = sxp; pyp = syp;
        }
    }
    g_need_render = 1;
}

static void paint_stroke_to(int mx, int my) {
    Window *w = &g_windows[APP_PAINT];
    if (!w->used) return;
    int ox, oy;
    paint_canvas_origin(w, &ox, &oy);
    int px = mx - ox, py = my - oy;
    if (paint_tool >= 2 && paint_shape_active) {
        paint_shape_x1 = px < 0 ? 0 : (px >= PAINT_W ? PAINT_W - 1 : px);
        paint_shape_y1 = py < 0 ? 0 : (py >= PAINT_H ? PAINT_H - 1 : py);
        g_need_render = 1;
        return;
    }
    if (px < -20 || py < -20 || px >= PAINT_W + 20 || py >= PAINT_H + 20) { paint_last_valid = 0; return; }
    if (!paint_last_valid) {
        paint_stamp_canvas(px, py);
        fb_putpixel(mx, my, paint_color);
        paint_last_x = px; paint_last_y = py; paint_last_valid = 1;
        /* repaint the stamp area on screen */
        for (int dy = -paint_brush; dy <= paint_brush; dy++)
            for (int dx = -paint_brush; dx <= paint_brush; dx++)
                if (dx * dx + dy * dy <= paint_brush * paint_brush)
                    fb_putpixel(mx + dx, my + dy, paint_color);
        return;
    }
    int dx = px - paint_last_x, dy = py - paint_last_y;
    int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    if (steps < 1) steps = 1;
    for (int i = 1; i <= steps; i++) {
        int sx = paint_last_x + dx * i / steps;
        int sy = paint_last_y + dy * i / steps;
        paint_stamp_canvas(sx, sy);
        for (int ddy = -paint_brush; ddy <= paint_brush; ddy++)
            for (int ddx = -paint_brush; ddx <= paint_brush; ddx++)
                if (ddx * ddx + ddy * ddy <= paint_brush * paint_brush)
                    fb_putpixel(ox + sx + ddx, oy + sy + ddy, paint_color);
    }
    paint_last_x = px; paint_last_y = py;
}

static short paint_fill_sx[4096], paint_fill_sy[4096];
static void paint_fill(int px, int py) {
    if (px < 0 || py < 0 || px >= PAINT_W || py >= PAINT_H) return;
    uint8_t target = paint_canvas[py * PAINT_W + px];
    uint8_t repl = paint_color_index(paint_color);
    if (target == repl) return;
    int sp = 0;
    paint_fill_sx[sp] = (short)px; paint_fill_sy[sp] = (short)py; sp++;
    while (sp > 0) {
        int x, y, x0, x1;
        sp--;
        x = paint_fill_sx[sp]; y = paint_fill_sy[sp];
        if (paint_canvas[y * PAINT_W + x] != target) continue;
        x0 = x;
        while (x0 > 0 && paint_canvas[y * PAINT_W + x0 - 1] == target) x0--;
        x1 = x;
        while (x1 < PAINT_W - 1 && paint_canvas[y * PAINT_W + x1 + 1] == target) x1++;
        for (int xx = x0; xx <= x1; xx++) paint_canvas[y * PAINT_W + xx] = repl;
        for (int dy = -1; dy <= 1; dy += 2) {
            int yy = y + dy;
            int inrun = 0;
            if (yy < 0 || yy >= PAINT_H) continue;
            for (int xx = x0; xx <= x1; xx++) {
                if (paint_canvas[yy * PAINT_W + xx] == target) {
                    if (!inrun && sp < 4096) {
                        paint_fill_sx[sp] = (short)xx; paint_fill_sy[sp] = (short)yy; sp++;
                    }
                    inrun = 1;
                } else inrun = 0;
            }
        }
    }
}

static void paint_draw(Window *w, int cx, int cy, int cw, int ch) {
    paint_ensure();
    fb_fill_rect(cx, cy, cw, ch, COL(226, 232, 240));
    /* toolbar panel behind the controls */
    fb_fill_rounded_gradient(cx + 8, cy + 5, cw - 16, 76, 10, COL(248, 250, 252), COL(203, 213, 225));
    fb_fill_rect(cx + 12, cy + 80, cw - 24, 1, COL(203, 213, 225));
    dtext(cx + 16, cy + 8, "Palette", COL(71, 85, 105), 1, cx, cw);
    for (int i = 0; i < 10; i++) {
        int x, y;
        paint_palette_rect(w, i, &x, &y);
        if (i == paint_selected) {
            /* white halo + dark ring around the active swatch */
            fb_fill_rounded(x - 4, y - 4, 34, 34, 11, COL(255, 255, 255));
            fb_fill_rounded(x - 2, y - 2, 30, 30, 9, COL(15, 23, 42));
        }
        fb_fill_rounded(x, y, 26, 26, 7, PAINT_COLORS[i]);
        /* gloss */
        fb_fill_rounded(x + 3, y + 3, 20, 8, 4, COL(255, 255, 255));
    }
    /* brush size buttons: white card, dot in the active colour */
    for (int i = 0; i < 3; i++) {
        int bx, by;
        paint_size_center(w, i, &bx, &by);
        int r = PAINT_SIZES[i];
        if (PAINT_SIZES[i] == paint_brush)
            fb_fill_rounded(bx - 16, by - 16, 32, 32, 10, COL(255, 255, 255));
        fb_fill_circle(bx, by, r, paint_color);
    }
    /* clear button: gradient rose pill */
    int cbx = cx + cw - 92, cby = cy + 10;
    /* undo button: white pill left of Clear (dimmed until a stroke is journalled) */
    {
        int ubx = cbx - 88;
        fb_fill_rounded_gradient(ubx, cby, 80, 28, 10, COL(255, 255, 255), COL(226, 232, 240));
        fb_fill_rounded(ubx + 4, cby + 3, 72, 8, 4, COL(255, 255, 255));
        dtext(ubx + 22, cby + 10, "Undo", paint_can_undo() ? COL(15, 23, 42) : COL(148, 163, 184), 1, cx, cw);
    }
    fb_fill_rounded_gradient(cbx, cby, 80, 28, 10, COL(251, 113, 133), COL(225, 29, 72));
    fb_fill_rounded(cbx + 4, cby + 3, 72, 8, 4, COL(255, 255, 255));
    dtext(cbx + 22, cby + 10, "Clear", COL(255, 255, 255), 1, cx, cw);
    /* tool buttons: brush / fill / line / rect / ellipse */
    {
        static const char *TLAB[5] = { "Brush", "Fill", "Line", "Rect", "Ellipse" };
        for (int ti = 0; ti < 5; ti++) {
            int tbx = cx + 16 + ti * 76, tby = cy + 48;
            if (paint_tool == ti) {
                fb_fill_rounded(tbx - 2, tby - 2, 72, 26, 9, COL(15, 23, 42));
                fb_fill_rounded_gradient(tbx, tby, 68, 22, 8, COL(85, 200, 250), COL(2, 132, 199));
                dtext(tbx + 10, tby + 7, TLAB[ti], COL(255, 255, 255), 1, cx, cw);
            } else {
                fb_fill_rounded_gradient(tbx, tby, 68, 22, 8, COL(255, 255, 255), COL(226, 232, 240));
                dtext(tbx + 10, tby + 7, TLAB[ti], COL(71, 85, 105), 1, cx, cw);
            }
        }
    }
    /* redo button: tools row, right-aligned under Clear */
    {
        int rbx = cx + cw - 92, rby = cy + 48;
        fb_fill_rounded_gradient(rbx, rby, 80, 22, 8, COL(255, 255, 255), COL(226, 232, 240));
        fb_fill_rounded(rbx + 4, rby + 3, 72, 7, 3, COL(255, 255, 255));
        dtext(rbx + 22, rby + 6, "Redo", paint_can_redo() ? COL(15, 23, 42) : COL(148, 163, 184), 1, cx, cw);
    }
    if (cw > 646) dtext(cx + 396, cy + 55, "R-click: eyedropper", COL(100, 116, 139), 1, cx, cw);
    /* canvas with a soft shadow frame */
    int ox, oy;
    paint_canvas_origin(w, &ox, &oy);
    draw_soft_shadow(ox - 3, oy - 3, PAINT_W + 6, PAINT_H + 6, 6);
    fb_fill_rounded(ox - 3, oy - 3, PAINT_W + 6, PAINT_H + 6, 4, COL(148, 163, 184));
    {
        const framebuffer_t *fb = fb_info();
        int dx0 = ox, dy0 = oy, sx0 = 0, sy0 = 0;
        if (dx0 < cx) { sx0 = cx - dx0; dx0 = cx; }
        if (dy0 < cy) { sy0 = cy - dy0; dy0 = cy; }
        int cwid = PAINT_W - sx0;
        if (dx0 + cwid > cx + cw) cwid = cx + cw - dx0;
        int chgt = PAINT_H - sy0;
        if (dy0 + chgt > cy + ch) chgt = cy + ch - dy0;
        if (cwid > 0 && chgt > 0) {
            for (int yy2 = 0; yy2 < chgt; yy2++) {
                volatile uint32_t *dst = &fb->pixels[(dy0 + yy2) * fb->pitch_pixels + dx0];
                const uint8_t *src = &paint_canvas[(sy0 + yy2) * PAINT_W + sx0];
                for (int xx2 = 0; xx2 < cwid; xx2++) dst[xx2] = paint_index_color(src[xx2]);
            }
        }
    }
    /* live shape preview (rasterised into the canvas on release) */
    if (paint_shape_active) {
        int x0 = ox + paint_shape_x0, y0 = oy + paint_shape_y0;
        int x1 = ox + paint_shape_x1, y1 = oy + paint_shape_y1;
        int th3 = paint_brush > 1 ? paint_brush : 1;
        if (paint_tool == 2) {
            draw_line(x0, y0, x1, y1, paint_color, th3);
        } else if (paint_tool == 3) {
            draw_line(x0, y0, x1, y0, paint_color, th3);
            draw_line(x1, y0, x1, y1, paint_color, th3);
            draw_line(x1, y1, x0, y1, paint_color, th3);
            draw_line(x0, y1, x0, y0, paint_color, th3);
        } else if (paint_tool == 4) {
            int cxp = (x0 + x1) / 2, cyp = (y0 + y1) / 2;
            int rx = (x1 > x0 ? x1 - x0 : x0 - x1) / 2;
            int ry = (y1 > y0 ? y1 - y0 : y0 - y1) / 2;
            int pxp = cxp + rx, pyp = cyp;
            for (int i = 1; i <= 48; i++) {
                int ph = i * 256 / 48;
                int sxp = cxp + rx * paint_cos64(ph) / 64;
                int syp = cyp + ry * paint_sin64(ph) / 64;
                draw_line(pxp, pyp, sxp, syp, paint_color, th3);
                pxp = sxp; pyp = syp;
            }
        }
    }
}

static void paint_click(int mx, int my) {
    Window *w = &g_windows[APP_PAINT];
    for (int i = 0; i < 10; i++) {
        int x, y;
        paint_palette_rect(w, i, &x, &y);
        if (mx >= x && mx < x + 26 && my >= y && my < y + 26) {
            paint_selected = i;
            paint_color = PAINT_COLORS[i];
            g_need_render = 1;
            return;
        }
    }
    for (int i = 0; i < 3; i++) {
        int bx, by;
        paint_size_center(w, i, &bx, &by);
        if (mx >= bx - 16 && mx < bx + 16 && my >= by - 16 && my < by + 16) {
            paint_brush = PAINT_SIZES[i];
            g_need_render = 1;
            return;
        }
    }
    for (int ti = 0; ti < 5; ti++) {
        int tbx = w->x + 2 + 16 + ti * 76, tby = w->y + TITLE_H + 48;
        if (mx >= tbx && mx < tbx + 68 && my >= tby && my < tby + 22) {
            paint_tool = ti;
            paint_shape_active = 0;
            g_need_render = 1;
            return;
        }
    }
    int ox, oy;
    paint_canvas_origin(w, &ox, &oy);
    if (mx >= ox - 3 && mx < ox + PAINT_W + 3 && my >= oy - 3 && my < oy + PAINT_H + 3) {
        if (paint_tool == 1) {
            paint_journal_invalidate();
            paint_fill(mx - ox, my - oy);
            g_need_render = 1;
            return;
        }
        if (paint_tool >= 2) {
            paint_shape_active = 1;
            paint_shape_x0 = paint_shape_x1 = (mx - ox < 0) ? 0 : (mx - ox >= PAINT_W ? PAINT_W - 1 : mx - ox);
            paint_shape_y0 = paint_shape_y1 = (my - oy < 0) ? 0 : (my - oy >= PAINT_H ? PAINT_H - 1 : my - oy);
            paint_drawing = 1;
            paint_last_valid = 0;
            paint_journal_begin();
            g_need_render = 1;
            return;
        }
        paint_drawing = 1;
        paint_last_valid = 0;
        paint_journal_begin();
        paint_stroke_to(mx, my);
        return;
    }
    /* undo button (left of Clear) */
    {
        int ubx = w->x + 2 + (w->w - 4) - 180, uby = w->y + TITLE_H + 10;
        if (mx >= ubx && mx < ubx + 80 && my >= uby && my < uby + 28) {
            paint_undo();
            return;
        }
    }
    /* redo button (tools row, under Clear) */
    {
        int rbx = w->x + 2 + (w->w - 4) - 92, rby = w->y + TITLE_H + 48;
        if (mx >= rbx && mx < rbx + 80 && my >= rby && my < rby + 22) {
            paint_redo_fn();
            return;
        }
    }
    /* clear button */
    int cbx = w->x + 2 + (w->w - 4) - 92, cby = w->y + TITLE_H + 10;
    if (mx >= cbx && mx < cbx + 80 && my >= cby && my < cby + 28) {
        paint_ready = 0;
        paint_ensure();
        paint_journal_invalidate();
        g_need_render = 1;
    }
}

/* ── System Monitor ── */
static int cpu_hist[90];
static int cpu_hist_n = 0;
static int cpu_load = 8;
static int cpu_activity = 0;

static void monitor_sample(void) {
    if (cpu_activity) { cpu_load += 16; cpu_activity = 0; }
    else cpu_load -= 5;
    int noise = (int)((timer_uptime_ms() / 53u) % 9u) - 4;
    cpu_load += noise;
    cpu_load = clampi(cpu_load, 2, 98);
    if (cpu_hist_n >= 90) {
        for (int i = 0; i < 89; i++) cpu_hist[i] = cpu_hist[i + 1];
        cpu_hist_n = 89;
    }
    cpu_hist[cpu_hist_n++] = cpu_load;
}

static void monitor_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    int y = cy + 14;
    draw_text_tracked(cx + 16, y, "CPU HISTORY", COL(71, 85, 105), 1, 2);
    y += 16;
    int gw = cw - 32, gh = 84;
    /* dark rounded graph panel with quarter gridlines + axis labels */
    fb_fill_rounded(cx + 16, y, gw, gh, 10, COL(15, 23, 42));
    for (int gp = 25; gp <= 75; gp += 25)
        fb_fill_rect(cx + 20, y + gh * gp / 100, gw - 8, 1, COL(51, 65, 85));
    {
        static const char *LAB[5] = { "100", "75", "50", "25", "0" };
        for (int li = 0; li < 5; li++) {
            int gp = 100 - li * 25;
            int ly = y + gh * (100 - gp) / 100;
            if (ly < y + 3) ly = y + 3;
            if (ly > y + gh - 11) ly = y + gh - 11;
            int lw = fb_text_width(LAB[li], 1);
            fb_draw_text(cx + 16 + gw - 8 - lw, ly, LAB[li], COL(148, 163, 184), 1);
        }
    }
    int bw = gw / 90;
    if (bw < 1) bw = 1;
    for (int i = 0; i < cpu_hist_n; i++) {
        int v = cpu_hist[i];
        uint32_t col = v > 75 ? COL(239, 68, 68) : (v > 45 ? COL(245, 158, 11) : COL(52, 211, 153));
        int bh = v * gh / 100;
        if (bh < 1) bh = 1;
        fb_fill_rect(cx + 16 + i * bw, y + gh - bh - 2, bw > 1 ? bw - 1 : 1, bh, col);
    }
    /* baseline */
    fb_fill_rect(cx + 20, y + gh - 3, gw - 8, 1, COL(100, 116, 139));
    y += gh + 16;

    /* stat cards: CPU load / guest RAM / uptime */
    {
        int cardw3 = (cw - 52) / 3;
        for (int ci = 0; ci < 3; ci++) {
            int px = cx + 16 + ci * (cardw3 + 10);
            draw_soft_shadow(px, y, cardw3, 54, 10);
            fb_fill_rounded(px, y, cardw3, 54, 10, COL(255, 255, 255));
            const char *lab = ci == 0 ? "CPU" : (ci == 1 ? "RAM FREE" : "UPTIME");
            draw_text_tracked(px + 12, y + 9, lab, COL(100, 116, 139), 1, 2);
            if (ci == 0) {
                char val[16];
                char tmp[16];
                val[0] = '\0';
                fmt_u32(tmp, (unsigned)cpu_load);
                kstrcat(val, tmp);
                kstrcat(val, "%");
                fb_draw_text(px + 12, y + 24, val, cpu_load > 75 ? COL(220, 38, 38) : COL(15, 23, 42), 2);
            } else if (ci == 1) {
                /* real numbers: kernel image+BSS vs the conventional-memory ceiling */
                extern char __bss_end;
                unsigned used = (unsigned)(uintptr_t)&__bss_end - 0x10000u;
                unsigned total = 0x9FC00u - 0x10000u;
                char val[16]; char tmp[16];
                val[0] = '\0';
                fmt_u32(tmp, (total - used) / 1024u);
                kstrcat(val, tmp);
                kstrcat(val, " KB");
                fb_draw_text(px + 12, y + 24, val, COL(15, 23, 42), 2);
                fb_fill_rounded(px + 12, y + 44, cardw3 - 24, 7, 3, COL(226, 232, 240));
                fb_fill_rounded_gradient(px + 12, y + 44, (cardw3 - 24) * (int)(used * 100 / total) / 100, 7, 3,
                                         lerp_color(g_accent, COL(255, 255, 255), 25),
                                         lerp_color(g_accent, COL(0, 0, 0), 10));
            } else {
                char val[16];
                char tmp[16];
                val[0] = '\0';
                fmt_u32(tmp, timer_uptime_s());
                kstrcat(val, tmp);
                kstrcat(val, "s");
                fb_draw_text(px + 12, y + 24, val, COL(15, 23, 42), 2);
            }
        }
        y += 54 + 16;
    }

    /* clock line */
    sky_time_t t;
    rtc_now(&t);
    char line[96];
    line[0] = '\0';
    kstrcat(line, "Clock: ");
    { char tmp[8]; fmt_pad2(tmp, t.hour); kstrcat(line, tmp); kstrcat(line, ":"); fmt_pad2(tmp, t.minute); kstrcat(line, tmp); kstrcat(line, ":"); fmt_pad2(tmp, t.second); kstrcat(line, tmp); }
    dtext(cx + 16, y, line, COL(30, 41, 59), 1, cx, cw);
    y += 24;

    draw_text_tracked(cx + 16, y, "PROCESSES (WINDOWS)", COL(71, 85, 105), 1, 2);
    y += 16;
    for (int i = 0; i < APP_COUNT; i++) {
        if (!g_windows[i].used) continue;
        /* mini app tile + name, status pill at right */
        draw_app_icon_tile(cx + 16, y - 2, 16, i);
        dtext(cx + 40, y + 2, APPS[i].name, COL(15, 23, 42), 1, cx, cw);
        const char *st = g_windows[i].minimized ? "minimized" : "running";
        if (focused_type() == i) st = "focused";
        int sw = fb_text_width(st, 1);
        int sx = cx + cw - 16 - sw - 14;
        fb_fill_rounded(sx, y - 1, sw + 14, 14, 7, COL(226, 232, 240));
        fb_draw_text(sx + 7, y + 2, st, COL(71, 85, 105), 1);
        y += 18;
        if (y > cy + ch - 16) break;
    }
}

/* ── Settings ── */
static void settings_theme_rect(Window *w, int i, int *x, int *y, int *rw, int *rh) {
    int inner = w->w - 36;
    int cardw = (inner - 36) / 4;
    *x = w->x + 18 + i * (cardw + 12);
    *y = w->y + TITLE_H + 56;
    *rw = cardw;
    *rh = 60;
}

static const uint32_t ACCENTS[5] = {
    COL(56, 189, 248), COL(167, 139, 250), COL(52, 211, 153), COL(251, 191, 36), COL(251, 113, 133)
};

static void settings_draw(Window *w, int cx, int cy, int cw, int ch) {
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    draw_text_tracked(cx + 18, cy + 14, "APPEARANCE", COL(15, 23, 42), 1, 2);
    dtext(cx + 18, cy + 34, "Wallpaper theme", COL(71, 85, 105), 1, cx, cw);
    for (int i = 0; i < 4; i++) {
        int x, y, rw, rh;
        settings_theme_rect(w, i, &x, &y, &rw, &rh);
        if (i == theme_idx) fb_fill_rounded(x - 3, y - 3, rw + 6, rh + 6, 12, g_accent);
        /* card preview: the theme's own gradient with a sparkle */
        fb_fill_rounded_gradient(x, y, rw, rh, 10,
                                 lerp_color(THEMES[i].top, COL(255, 255, 255), 16), THEMES[i].bot);
        fb_fill_rounded(x + 4, y + 4, rw - 8, 10, 5, COL(255, 255, 255));
        draw_sparkle(x + rw - 16, y + 18, 6, COL(255, 255, 255));
        dtext(x + 8, y + rh + 8, THEMES[i].name, COL(30, 41, 59), 1, cx, cw);
    }

    int ay = cy + 170;
    dtext(cx + 18, ay, "Accent color", COL(71, 85, 105), 1, cx, cw);
    for (int i = 0; i < 5; i++) {
        int x = cx + 18 + i * 52, yy = ay + 20;
        if (ACCENTS[i] == g_accent) fb_fill_rounded(x - 3, yy - 3, 40, 40, 12, COL(15, 23, 42));
        fb_fill_rounded(x, yy, 34, 34, 10, ACCENTS[i]);
        fb_fill_rounded(x + 4, yy + 4, 26, 9, 4, COL(255, 255, 255));
    }

    int ty = cy + 238;
    dtext(cx + 18, ty + 6, "Window shadows", COL(71, 85, 105), 1, cx, cw);
    int tx = cx + 190, tw = 58, th = 28;
    if (g_shadows) {
        fb_fill_rounded_gradient(tx, ty, tw, th, 14,
                                 lerp_color(g_accent, COL(255, 255, 255), 25),
                                 lerp_color(g_accent, COL(0, 0, 0), 10));
    } else {
        fb_fill_rounded(tx, ty, tw, th, 14, COL(203, 213, 225));
    }
    fb_fill_rounded(g_shadows ? tx + tw - 24 : tx + 4, ty + 4, 20, 20, 10, COL(255, 255, 255));

    int gy2 = cy + 274;
    dtext(cx + 18, gy2 + 6, "Frosted glass", COL(71, 85, 105), 1, cx, cw);
    if (g_glass) {
        fb_fill_rounded_gradient(tx, gy2, tw, th, 14,
                                 lerp_color(g_accent, COL(255, 255, 255), 25),
                                 lerp_color(g_accent, COL(0, 0, 0), 10));
    } else {
        fb_fill_rounded(tx, gy2, tw, th, 14, COL(203, 213, 225));
    }
    fb_fill_rounded(g_glass ? tx + tw - 24 : tx + 4, gy2 + 4, 20, 20, 10, COL(255, 255, 255));

    int dy2 = cy + 316;
    dtext(cx + 18, dy2, "Display", COL(71, 85, 105), 1, cx, cw);
    /* info card behind the display lines */
    fb_fill_rounded(cx + 18, dy2 + 14, cw - 36, 48, 10, COL(255, 255, 255));
    fb_fill_rect(cx + 28, dy2 + 61, cw - 56, 1, COL(241, 245, 249));
    const framebuffer_t *fb = fb_info();
    char line[96];
    line[0] = '\0';
    kstrcat(line, "Bochs VBE ");
    { char tmp[16]; fmt_u32(tmp, (unsigned)fb->width); kstrcat(line, tmp); kstrcat(line, "x"); fmt_u32(tmp, (unsigned)fb->height); kstrcat(line, tmp); kstrcat(line, "x32 @ 0x"); fmt_u32(tmp, fb->base); kstrcat(line, tmp); }
    dtext(cx + 28, dy2 + 22, line, COL(30, 41, 59), 1, cx, cw);
    dtext(cx + 28, dy2 + 40, "PS/2 keyboard + mouse, COM1 serial console", COL(30, 41, 59), 1, cx, cw);
}

static void settings_click(int mx, int my) {
    Window *w = &g_windows[APP_SETTINGS];
    for (int i = 0; i < 4; i++) {
        int x, y, rw, rh;
        settings_theme_rect(w, i, &x, &y, &rw, &rh);
        if (mx >= x && mx < x + rw && my >= y && my < y + rh) {
            theme_idx = i;
            g_accent = THEMES[i].accent;
            g_need_render = 1;
            return;
        }
    }
    int ay = w->y + TITLE_H + 170;
    for (int i = 0; i < 5; i++) {
        int x = w->x + 2 + 18 + i * 52, yy = ay + 20;
        if (mx >= x && mx < x + 34 && my >= yy && my < yy + 34) {
            g_accent = ACCENTS[i];
            g_need_render = 1;
            return;
        }
    }
    int ty = w->y + TITLE_H + 238;
    int tx = w->x + 2 + 190;
    if (mx >= tx && mx < tx + 58 && my >= ty && my < ty + 28) {
        g_shadows = !g_shadows;
        g_need_render = 1;
        return;
    }
    int gy2 = w->y + TITLE_H + 274;
    if (mx >= tx && mx < tx + 58 && my >= gy2 && my < gy2 + 28) {
        g_glass = !g_glass;
        g_need_render = 1;
    }
}

/* ── About ── */
static void about_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rect(cx, cy, cw, ch, COL(248, 250, 252));
    int midx = cx + cw / 2;
    /* sparkle logo with a soft accent halo */
    fb_blend_circle_soft(midx, cy + 58, 54, g_accent, 40);
    draw_sparkle(midx, cy + 58, 26, g_accent);
    draw_sparkle(midx, cy + 58, 13, lerp_color(g_accent, COL(255, 255, 255), 55));
    draw_sparkle(midx + 40, cy + 34, 7, g_accent);
    draw_sparkle(midx - 38, cy + 44, 5, lerp_color(g_accent, COL(255, 255, 255), 30));
    draw_text_centered(midx, cy + 104, "Sky OS", COL(15, 23, 42), 3);
    draw_text_centered_tracked(midx, cy + 138, "1.0  AURORA", COL(71, 85, 105), 1, 2);
    /* spec card with hairline dividers */
    const char *lines[] = {
        "Native freestanding x86_32 kernel (SkyKernel 1.0)",
        "Boots on hardware and in QEMU from sky.img",
        "Drivers: VGA/VBE, serial, PS/2 keyboard + mouse,",
        "PIT timer, CMOS RTC, PCI enumeration, ATA IDE PIO",
        "Desktop: window manager + 7 native apps + Sky AI",
        "The OS that listens - on real hardware, not a browser.",
    };
    int cardy = cy + 166;
    int cardw = cw - 48;
    if (cardw > 580) cardw = 580;
    int cardh = 6 * 16 + 14;
    draw_soft_shadow(midx - cardw / 2, cardy, cardw, cardh, 12);
    fb_fill_rounded(midx - cardw / 2, cardy, cardw, cardh, 12, COL(255, 255, 255));
    int y = cardy + 13;
    for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
        draw_text_centered(midx, y, lines[i], COL(51, 65, 85), 1);
        if (i + 1 < sizeof(lines) / sizeof(lines[0]))
            fb_fill_rect(midx - cardw / 2 + 18, y + 13, cardw - 36, 1, COL(241, 245, 249));
        y += 16;
    }
    /* driver chips */
    {
        static const char *chips[] = { "VBE", "PS/2", "PCI", "ATA", "RTC", "PIT", "COM1" };
        int total = 0;
        for (unsigned ci = 0; ci < sizeof(chips) / sizeof(chips[0]); ci++)
            total += fb_text_width(chips[ci], 1) + 16 + 8;
        int chipx = midx - total / 2 + 4;
        int chipy = cardy + cardh + 16;
        for (unsigned ci = 0; ci < sizeof(chips) / sizeof(chips[0]); ci++) {
            int cw2 = fb_text_width(chips[ci], 1) + 16;
            fb_fill_rounded(chipx, chipy, cw2, 16, 8, COL(226, 232, 240));
            fb_draw_text(chipx + 8, chipy + 4, chips[ci], COL(71, 85, 105), 1);
            chipx += cw2 + 8;
        }
    }
    /* footer */
    draw_text_centered_tracked(midx, cy + ch - 24, "NATIVE KERNEL - NO WEB", COL(100, 116, 139), 1, 2);
}

/* ── Calculator ── */
/* Entry-buffer state machine: type a number, press an operator,
 * type the next number, press = (or another operator to chain). */
static char calc_entry[24] = "0";
static char calc_expr[40] = "";
static double calc_acc = 0.0;
static char calc_pending = 0;    /* 0 or one of + - * / */
static int calc_typing = 1;
static int calc_evaluated = 0;
static int calc_error = 0;
static int calc_sci = 0;   /* 0 = standard keypad, 1 = scientific */
static int calc_deg = 1;   /* 1 = trig in degrees, 0 = radians */
static double calc_mem = 0.0;

static void calc_reset(void) {
    calc_entry[0] = '0'; calc_entry[1] = '\0';
    calc_expr[0] = '\0';
    calc_acc = 0.0;
    calc_pending = 0;
    calc_typing = 1;
    calc_evaluated = 0;
    calc_error = 0;
}

static double calc_parse(const char *s) {
    double v = 0.0;
    int neg = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10.0 + (double)(*s - '0'); s++; }
    if (*s == '.') {
        double f = 0.1;
        s++;
        while (*s >= '0' && *s <= '9') { v += (double)(*s - '0') * f; f *= 0.1; s++; }
    }
    return neg ? -v : v;
}

static void calc_fmt_u64(char *dst, unsigned long long v) {
    char rev[24];
    int n = 0;
    if (v == 0) { dst[0] = '0'; dst[1] = '\0'; return; }
    while (v != 0) { rev[n++] = (char)('0' + (int)(v % 10ull)); v /= 10ull; }
    int i = 0;
    while (n > 0) dst[i++] = rev[--n];
    dst[i] = '\0';
}

/* Format with up to 8 fractional digits, trailing zeros trimmed.
 * NaN / overflow display as "Error". */
static void calc_format(double v, char *out) {
    if (v != v || v > 1e15 || v < -1e15) { kstrcpy(out, "Error"); return; }
    int o = 0;
    double a = v;
    if (a < 0) { out[o++] = '-'; a = -a; }
    a += 5e-9;                        /* round half-up at digit 8 */
    unsigned long long ip = (unsigned long long)a;
    double frac = a - (double)ip;
    calc_fmt_u64(out + o, ip);
    o += (int)kstrlen(out);
    if (frac > 1e-9) {
        out[o++] = '.';
        for (int i = 0; i < 8; i++) {
            frac *= 10.0;
            int d = (int)frac;
            if (d > 9) d = 9;
            if (d < 0) d = 0;
            out[o++] = (char)('0' + d);
            frac -= (double)d;
        }
        while (o > 0 && out[o - 1] == '0') o--;
        if (o > 0 && out[o - 1] == '.') o--;
    }
    out[o] = '\0';
    if (o == 0 || (o == 1 && out[0] == '-')) { out[0] = '0'; out[1] = '\0'; }
}

static double calc_apply(char op, double a, double b) {
    switch (op) {
        case '+': return a + b;
        case '-': return a - b;
        case '*': return a * b;
        case '/':
            if (b == 0.0) { calc_error = 1; return 0.0; }
            return a / b;
        default: return b;
    }
}

static const char *calc_op_sym(char op) {
    return op == '*' ? "x" : op == '/' ? "/" : op == '+' ? "+" : "-";
}

static void calc_set_expr(const char *lhs, char op, const char *rhs) {
    calc_expr[0] = '\0';
    kstrcat(calc_expr, lhs);
    if (op) {
        kstrcat(calc_expr, " ");
        kstrcat(calc_expr, calc_op_sym(op));
    }
    if (rhs) {
        kstrcat(calc_expr, " ");
        kstrcat(calc_expr, rhs);
    }
}

static void calc_digit(char d) {
    if (calc_error) calc_reset();
    if (!calc_typing || calc_evaluated) {
        calc_entry[0] = d; calc_entry[1] = '\0';
        calc_typing = 1; calc_evaluated = 0;
        return;
    }
    int len = (int)kstrlen(calc_entry);
    if (len == 1 && calc_entry[0] == '0') { calc_entry[0] = d; return; }
    if (len == 2 && calc_entry[0] == '-' && calc_entry[1] == '0') { calc_entry[1] = d; return; }
    if (len < 20) { calc_entry[len] = d; calc_entry[len + 1] = '\0'; }
}

static void calc_dot(void) {
    if (calc_error) calc_reset();
    if (!calc_typing || calc_evaluated) {
        kstrcpy(calc_entry, "0.");
        calc_typing = 1; calc_evaluated = 0;
        return;
    }
    for (int i = 0; calc_entry[i]; i++)
        if (calc_entry[i] == '.') return;
    int len = (int)kstrlen(calc_entry);
    if (len < 20) { calc_entry[len] = '.'; calc_entry[len + 1] = '\0'; }
}

static void calc_negate(void) {
    if (calc_error) return;
    int len = (int)kstrlen(calc_entry);
    if (calc_entry[0] == '-') {
        for (int i = 0; i < len; i++) calc_entry[i] = calc_entry[i + 1];
    } else if (len < 20) {
        for (int i = len; i >= 0; i--) calc_entry[i + 1] = calc_entry[i];
        calc_entry[0] = '-';
    }
    calc_typing = 1;
    calc_evaluated = 0;
}

static void calc_percent(void) {
    if (calc_error) return;
    calc_format(calc_parse(calc_entry) / 100.0, calc_entry);
    calc_typing = 1;
    calc_evaluated = 0;
}

static void calc_backspace(void) {
    if (calc_error) { calc_reset(); return; }
    if (!calc_typing) return;
    int len = (int)kstrlen(calc_entry);
    if (len <= 1 || (len == 2 && calc_entry[0] == '-'))
        kstrcpy(calc_entry, "0");
    else
        calc_entry[len - 1] = '\0';
}

static void calc_fail(void) {
    kstrcpy(calc_entry, "Error");
    calc_pending = 0;
    calc_typing = 0;
    calc_evaluated = 0;
    calc_expr[0] = '\0';
}

/* ── scientific helpers (no libm in the kernel) ── */
static double calc_sqrt(double v) {
    if (v <= 0) return 0.0;
    double g = v > 1.0 ? v : 1.0;
    for (int i = 0; i < 80; i++) g = 0.5 * (g + v / g);
    return g;
}
static double calc_sin_rad(double x) {   /* Taylor to x^17, |x| <= pi */
    double x2 = x * x;
    double r = 1.0 / 355687428096000.0;
    r = r * x2 - 1.0 / 1307674368000.0;
    r = r * x2 + 1.0 / 6227020800.0;
    r = r * x2 - 1.0 / 39916800.0;
    r = r * x2 + 1.0 / 362880.0;
    r = r * x2 - 1.0 / 5040.0;
    r = r * x2 + 1.0 / 120.0;
    r = r * x2 - 1.0 / 6.0;
    return x * (1.0 + x2 * r);
}
static double calc_cos_rad(double x) {   /* Taylor to x^16, |x| <= pi */
    double x2 = x * x;
    double r = 1.0 / 20922789888000.0;
    r = r * x2 - 1.0 / 87178291200.0;
    r = r * x2 + 1.0 / 479001600.0;
    r = r * x2 - 1.0 / 3628800.0;
    r = r * x2 + 1.0 / 40320.0;
    r = r * x2 - 1.0 / 720.0;
    r = r * x2 + 1.0 / 24.0;
    r = r * x2 - 1.0 / 2.0;
    return 1.0 + x2 * r;
}
static double calc_deg_reduce(double deg) {   /* degrees -> radians in [-pi, pi] */
    double q = (double)(long long)(deg / 360.0);
    double rem = deg - q * 360.0;
    if (rem > 180.0) rem -= 360.0;
    if (rem < -180.0) rem += 360.0;
    return rem * 3.14159265358979 / 180.0;
}
static double calc_rad_reduce(double rad) {   /* radians -> [-pi, pi] */
    double twopi = 6.28318530717959;
    double q = (double)(long long)(rad / twopi);
    double rem = rad - q * twopi;
    if (rem > 3.14159265358979) rem -= twopi;
    if (rem < -3.14159265358979) rem += twopi;
    return rem;
}

static void calc_unary(char kind) {
    if (calc_error) return;
    char old[24];
    kstrcpy(old, calc_entry);
    double v = calc_parse(calc_entry);
    double r = v;
    const char *nm = "";
    switch (kind) {
        case 'q': nm = "sqrt"; if (v < 0) { calc_fail(); return; } r = calc_sqrt(v); break;
        case 'w': nm = "sqr"; r = v * v; break;
        case 'i': nm = "inv"; if (v == 0.0) { calc_fail(); return; } r = 1.0 / v; break;
        case 'S': nm = "sin"; r = calc_sin_rad(calc_deg ? calc_deg_reduce(v) : calc_rad_reduce(v)); break;
        case 'O': nm = "cos"; r = calc_cos_rad(calc_deg ? calc_deg_reduce(v) : calc_rad_reduce(v)); break;
        case 'T': nm = "tan"; { double rd = calc_deg ? calc_deg_reduce(v) : calc_rad_reduce(v); r = calc_sin_rad(rd) / calc_cos_rad(rd); } break;
        default: return;
    }
    calc_format(r, calc_entry);
    if (calc_entry[0] == 'E') { calc_fail(); return; }   /* overflow/trig pole */
    calc_expr[0] = '\0';
    kstrcat(calc_expr, nm);
    kstrcat(calc_expr, "(");
    kstrcat(calc_expr, old);
    kstrcat(calc_expr, ")");
    calc_typing = 1;
    calc_evaluated = 0;
}

static void calc_insert_value(double v, const char *nm) {
    if (calc_error) calc_reset();
    calc_format(v, calc_entry);
    if (calc_entry[0] == 'E') { calc_fail(); return; }
    kstrcpy(calc_expr, nm);
    calc_typing = 1;
    calc_evaluated = 0;
}

static void calc_op_press(char op) {
    if (calc_error) calc_reset();
    if (calc_pending && calc_typing) {
        calc_acc = calc_apply(calc_pending, calc_acc, calc_parse(calc_entry));
        if (calc_error) { calc_fail(); return; }
        char buf[32];
        calc_format(calc_acc, buf);
        kstrcpy(calc_entry, buf);
    } else if (!calc_pending) {
        calc_acc = calc_parse(calc_entry);
    }
    calc_pending = op;
    calc_typing = 0;
    calc_evaluated = 0;
    char buf[32];
    calc_format(calc_acc, buf);
    calc_set_expr(buf, op, 0);
}

static void calc_equals(void) {
    if (calc_error || !calc_pending) return;
    double cur = calc_parse(calc_entry);
    double res = calc_apply(calc_pending, calc_acc, cur);
    char ab[32], bb[32];
    calc_format(calc_acc, ab);
    calc_format(cur, bb);
    calc_set_expr(ab, calc_pending, bb);
    if (calc_error) { calc_fail(); return; }
    calc_acc = res;
    calc_format(res, calc_entry);
    calc_pending = 0;
    calc_typing = 0;
    calc_evaluated = 1;
}

static void calc_key(char c) {
    if (c >= '0' && c <= '9') calc_digit(c);
    else if (c == '.') calc_dot();
    else if (c == '+' || c == '-' || c == '*' || c == '/') calc_op_press(c);
    else if (c == '\n' || c == '=') calc_equals();
    else if (c == '\b') calc_backspace();
    else if (c == '%') calc_percent();
    else if (c == 'N') calc_negate();
    else if (c == 'c' || c == 'C') calc_reset();
    else if (c == 'q' || c == 'Q') calc_unary('q');
    else if (c == 'w' || c == 'W' || c == '^') calc_unary('w');
    else if (c == 'i' || c == 'I') calc_unary('i');
    else if (c == 's' || c == 'S') calc_unary('S');
    else if (c == 'o' || c == 'O') calc_unary('O');
    else if (c == 't' || c == 'T') calc_unary('T');
    else if (c == 'p' || c == 'P') calc_insert_value(3.14159265358979, "pi");
    else if (c == 'e') calc_insert_value(2.718281828459045, "e");
    else if (c == 'a' || c == 'A') calc_insert_value(calc_acc, "Ans");
    else if (c == 'd' || c == 'D') calc_deg = !calc_deg;
}

static const char *CALC_LABELS[19] = {
    "C", "+/-", "%", "/",
    "7", "8", "9", "x",
    "4", "5", "6", "-",
    "1", "2", "3", "+",
    "0", ".", "=",
};
static const char CALC_ACTIONS[19] = {
    'C', 'N', '%', '/',
    '7', '8', '9', '*',
    '4', '5', '6', '-',
    '1', '2', '3', '+',
    '0', '.', '=',
};

static const char *SCI_LABELS[29] = {
    "sqrt", "x^2", "1/x", "pi", "C",
    "sin", "cos", "tan", "+/-", "%",
    "7", "8", "9", "/", "del",
    "4", "5", "6", "x", "Ans",
    "1", "2", "3", "-", "e",
    "0", ".", "+", "=",
};
static const char SCI_ACTIONS[29] = {
    'q', 'w', 'i', 'p', 'C',
    'S', 'O', 'T', 'N', '%',
    '7', '8', '9', '/', '\b',
    '4', '5', '6', '*', 'a',
    '1', '2', '3', '-', 'e',
    '0', '.', '+', '=',
};

static void calc_button_rect(int idx, int cx, int cy, int cw, int ch,
                             int *bx, int *by, int *bw, int *bh) {
    const int pad = 12, gap = 8;
    if (calc_sci) {
        int bw1 = (cw - 2 * pad - 4 * gap) / 5;
        int bh1 = (ch - 124 - pad - 5 * gap) / 6;
        if (bh1 < 8) bh1 = 8;
        int r, c, span = 1;
        if (idx < 25) { r = idx / 5; c = idx % 5; }
        else if (idx == 25) { r = 5; c = 0; span = 2; }
        else if (idx == 26) { r = 5; c = 2; }
        else if (idx == 27) { r = 5; c = 3; }
        else { r = 5; c = 4; }
        *bx = cx + pad + c * (bw1 + gap);
        *by = cy + 124 + r * (bh1 + gap);
        *bw = span * bw1 + (span - 1) * gap;
        *bh = bh1;
        return;
    }
    int bw1 = (cw - 2 * pad - 3 * gap) / 4;
    int top = cy + 124;                       /* display 88 + memory strip */
    int bh1 = (ch - 124 - pad - 4 * gap) / 5;
    if (bh1 < 8) bh1 = 8;
    int r, c, span;
    if (idx < 4) { r = 0; c = idx; span = 1; }
    else if (idx < 8) { r = 1; c = idx - 4; span = 1; }
    else if (idx < 12) { r = 2; c = idx - 8; span = 1; }
    else if (idx < 16) { r = 3; c = idx - 12; span = 1; }
    else if (idx == 16) { r = 4; c = 0; span = 2; }   /* 0 is double-wide */
    else if (idx == 17) { r = 4; c = 2; span = 1; }
    else { r = 4; c = 3; span = 1; }
    *bx = cx + pad + c * (bw1 + gap);
    *by = top + r * (bh1 + gap);
    *bw = span * bw1 + (span - 1) * gap;
    *bh = bh1;
}

static void calc_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rounded(cx, cy, cw, 88, 10, COL(15, 23, 42));
    {
        const char *pt = calc_sci ? "SCI" : "STD";
        fb_fill_rounded(cx + 10, cy + 8, 52, 20, 10, calc_sci ? g_accent : COL(51, 65, 85));
        fb_draw_text(cx + 10 + (52 - fb_text_width(pt, 1)) / 2, cy + 14, pt, COL(255, 255, 255), 1);
    }
    {
        const char *dt = calc_deg ? "DEG" : "RAD";
        fb_fill_rounded(cx + 72, cy + 8, 52, 20, 10, calc_deg ? COL(51, 65, 85) : g_accent);
        fb_draw_text(cx + 72 + (52 - fb_text_width(dt, 1)) / 2, cy + 14, dt, COL(255, 255, 255), 1);
    }
    if (calc_mem != 0.0) fb_draw_text(cx + 134, cy + 14, "M", COL(148, 163, 184), 1);
    if (calc_expr[0]) {
        int ew = fb_text_width(calc_expr, 1);
        fb_draw_text(cx + cw - 14 - ew, cy + 9, calc_expr, COL(148, 163, 184), 1);
    }
    {
        int scale = (int)kstrlen(calc_entry) > 11 ? 1 : 2;
        uint32_t col = calc_error ? COL(251, 113, 133) : COL(248, 250, 252);
        int tw = fb_text_width(calc_entry, scale);
        fb_draw_text(cx + cw - 14 - tw, cy + 88 - 16 * scale - 9, calc_entry, col, scale);
    }
    /* memory strip: MC MR MS M+ M- */
    {
        static const char *MLAB[5] = { "MC", "MR", "MS", "M+", "M-" };
        int mbw = (cw - 24 - 4 * 8) / 5;
        for (int i = 0; i < 5; i++) {
            int mbx = cx + 12 + i * (mbw + 8);
            int dim = (i <= 1 && calc_mem == 0.0);
            fb_fill_rounded(mbx, cy + 94, mbw, 24, 8, dim ? COL(226, 232, 240) : COL(30, 41, 59));
            fb_draw_text(mbx + (mbw - fb_text_width(MLAB[i], 1)) / 2, cy + 99, MLAB[i],
                         dim ? COL(148, 163, 184) : COL(226, 232, 240), 1);
        }
    }
    int nbtn = calc_sci ? 29 : 19;
    for (int i = 0; i < nbtn; i++) {
        int bx, by, bw, bh;
        calc_button_rect(i, cx, cy, cw, ch, &bx, &by, &bw, &bh);
        char act = calc_sci ? SCI_ACTIONS[i] : CALC_ACTIONS[i];
        uint32_t bg, fg;
        if (act == '=') { bg = g_accent; fg = COL(255, 255, 255); }
        else if (act == 'C') { bg = COL(251, 207, 232); fg = COL(159, 18, 57); }
        else if (act == '+' || act == '-' || act == '*' || act == '/' ||
                 act == '%' || act == 'N' || act == 'q' || act == 'w' ||
                 act == 'i' || act == 'S' || act == 'O' || act == 'T' ||
                 act == 'p' || act == 'e' || act == 'a') {
            bg = COL(224, 242, 254); fg = COL(2, 132, 199);
        } else { bg = COL(255, 255, 255); fg = COL(15, 23, 42); }
        fb_fill_rounded(bx, by, bw, bh, 10, bg);
        const char *lab = calc_sci ? SCI_LABELS[i] : CALC_LABELS[i];
        int tw = fb_text_width(lab, 1);
        fb_draw_text(bx + (bw - tw) / 2, by + (bh - 16) / 2, lab, fg, 1);
    }
}

static void calc_click(int mx, int my) {
    Window *w = &g_windows[APP_CALC];
    int cx = w->x + 2, cy = w->y + TITLE_H, cw = w->w - 4, ch = w->h - TITLE_H - 2;
    if (point_in(mx, my, cx + 10, cy + 8, 52, 20)) {
        calc_sci = !calc_sci;
        g_need_render = 1;
        return;
    }
    if (point_in(mx, my, cx + 72, cy + 8, 52, 20)) {
        calc_deg = !calc_deg;
        g_need_render = 1;
        return;
    }
    {
        int mbw = (cw - 24 - 4 * 8) / 5;
        for (int i = 0; i < 5; i++) {
            int mbx = cx + 12 + i * (mbw + 8);
            if (point_in(mx, my, mbx, cy + 94, mbw, 24)) {
                double cur = calc_parse(calc_entry);
                if (i == 0) calc_mem = 0.0;
                else if (i == 1) calc_insert_value(calc_mem, "MR");
                else if (i == 2) calc_mem = cur;
                else if (i == 3) calc_mem += cur;
                else calc_mem -= cur;
                g_need_render = 1;
                return;
            }
        }
    }
    int nbtn = calc_sci ? 29 : 19;
    for (int i = 0; i < nbtn; i++) {
        int bx, by, bw, bh;
        calc_button_rect(i, cx, cy, cw, ch, &bx, &by, &bw, &bh);
        if (mx >= bx && mx < bx + bw && my >= by && my < by + bh) {
            calc_key(calc_sci ? SCI_ACTIONS[i] : CALC_ACTIONS[i]);
            break;
        }
    }
    g_need_render = 1;
}

static int point_in(int mx, int my, int x, int y, int w, int h); /* defined below */

/* ── Minesweeper ── */
#define MS_W 9
#define MS_H 9
#define MS_N (MS_W * MS_H)
#define MS_MINES 10

static uint8_t ms_mine[MS_N], ms_open[MS_N], ms_flag[MS_N];
static int ms_started = 0, ms_over = 0, ms_won = 0;
static int ms_opened = 0, ms_flags = 0, ms_exploded = -1;
static uint32_t ms_start_ms = 0, ms_end_ms = 0, ms_rng = 0;

static const uint32_t MS_NUMCOL[9] = {
    COL(71, 85, 105), COL(59, 130, 246), COL(34, 197, 94), COL(248, 113, 113),
    COL(129, 140, 248), COL(220, 38, 38), COL(45, 212, 191), COL(226, 232, 240), COL(148, 163, 184)
};

static void ms_geom(int cx, int cy, int cw, int ch, int *gx, int *gy, int *cell) {
    int c = (cw - 24) / MS_W;
    int c2 = (ch - 116) / MS_H;
    if (c2 < c) c = c2;
    if (c < 22) c = 22;
    *cell = c;
    *gx = cx + (cw - MS_W * c) / 2;
    *gy = cy + 96;
}

static int ms_count(int idx) {
    int x = idx % MS_W, y = idx / MS_W, n = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            if (!dx && !dy) continue;
            int nx = x + dx, ny = y + dy;
            if (nx >= 0 && nx < MS_W && ny >= 0 && ny < MS_H && ms_mine[ny * MS_W + nx]) n++;
        }
    return n;
}

static void ms_reset(void) {
    for (int i = 0; i < MS_N; i++) { ms_mine[i] = 0; ms_open[i] = 0; ms_flag[i] = 0; }
    ms_started = 0; ms_over = 0; ms_won = 0;
    ms_opened = 0; ms_flags = 0; ms_exploded = -1;
}

static void ms_place(int safe) {
    ms_rng = timer_uptime_ms() * 2654435761u ^ 0x9E3779B9u ^ (uint32_t)(safe + 1) * 97u;
    if (!ms_rng) ms_rng = 0xA5A5A5A5u;
    int sx = safe % MS_W, sy = safe / MS_W, placed = 0;
    while (placed < MS_MINES) {
        ms_rng = ms_rng * 1664525u + 1013904223u;
        int idx = (int)((ms_rng >> 8) % MS_N);
        if (ms_mine[idx]) continue;
        int x = idx % MS_W, y = idx / MS_W;
        if (x >= sx - 1 && x <= sx + 1 && y >= sy - 1 && y <= sy + 1) continue;
        ms_mine[idx] = 1;
        placed++;
    }
}

static void ms_reveal(int idx) {
    uint8_t stack[MS_N];
    int sp = 0;
    stack[sp++] = (uint8_t)idx;
    while (sp > 0) {
        int cur = stack[--sp];
        if (ms_open[cur] || ms_flag[cur]) continue;
        ms_open[cur] = 1;
        ms_opened++;
        if (ms_count(cur) == 0) {
            int x = cur % MS_W, y = cur / MS_W;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    if (!dx && !dy) continue;
                    int nx = x + dx, ny = y + dy;
                    if (nx >= 0 && nx < MS_W && ny >= 0 && ny < MS_H) {
                        int nidx = ny * MS_W + nx;
                        if (!ms_open[nidx] && !ms_flag[nidx] && sp < MS_N) stack[sp++] = (uint8_t)nidx;
                    }
                }
        }
    }
}

static int ms_cell_at(int mx, int my, int *idx) {
    Window *w = &g_windows[APP_MINES];
    int cx = w->x + 2, cy = w->y + TITLE_H, cw = w->w - 4, ch = w->h - TITLE_H - 2;
    int gx, gy, cell;
    ms_geom(cx, cy, cw, ch, &gx, &gy, &cell);
    int gap = 3;
    int px = mx - gx, py = my - gy;
    if (px < 0 || py < 0) return 0;
    int col = px / (cell + gap), row = py / (cell + gap);
    if (col >= MS_W || row >= MS_H) return 0;
    if (px % (cell + gap) >= cell || py % (cell + gap) >= cell) return 0;
    *idx = row * MS_W + col;
    return 1;
}

static void ms_face_rect(int cx, int cy, int cw, int *fx, int *fy) {
    *fx = cx + cw / 2 - 22;
    *fy = cy + 23;
}

static void mines_click(int mx, int my) {
    Window *w = &g_windows[APP_MINES];
    int cx = w->x + 2, cy = w->y + TITLE_H, cw = w->w - 4;
    int fx, fy;
    ms_face_rect(cx, cy, cw, &fx, &fy);
    if (point_in(mx, my, fx, fy, 44, 44)) { ms_reset(); g_need_render = 1; return; }
    if (ms_over || my < cy + 84) return;
    int idx;
    if (!ms_cell_at(mx, my, &idx)) return;
    if (ms_flag[idx] || ms_open[idx]) return;
    if (!ms_started) {
        ms_place(idx);
        ms_started = 1;
        ms_start_ms = timer_uptime_ms();
    }
    if (ms_mine[idx]) {
        ms_open[idx] = 1;
        ms_opened++;
        ms_exploded = idx;
        ms_over = 1;
        ms_end_ms = timer_uptime_ms();
    } else {
        ms_reveal(idx);
        if (ms_opened >= MS_N - MS_MINES) {
            ms_won = 1;
            ms_over = 1;
            ms_end_ms = timer_uptime_ms();
        }
    }
    g_need_render = 1;
}

static void mines_flag_click(int mx, int my) {
    if (ms_over) return;
    int idx;
    if (!ms_cell_at(mx, my, &idx)) return;
    if (ms_open[idx]) return;
    ms_flag[idx] = !ms_flag[idx];
    ms_flags += ms_flag[idx] ? 1 : -1;
    g_need_render = 1;
}

static void ms_digit3(int x, int y, int v, int scale) {
    char b[6];
    if (v < 0) {
        b[0] = '-';
        b[1] = (char)('0' + ((-v) / 10) % 10);
        b[2] = (char)('0' + (-v) % 10);
        b[3] = '\0';
    } else {
        if (v > 999) v = 999;
        b[0] = (char)('0' + (v / 100) % 10);
        b[1] = (char)('0' + (v / 10) % 10);
        b[2] = (char)('0' + v % 10);
        b[3] = '\0';
    }
    fb_draw_text(x, y, b, COL(248, 113, 113), scale);
}

static void ms_draw_mine(int cx, int cy, int r, uint32_t color) {
    int t = r / 3; if (t < 2) t = 2;
    int sp = r + 3;
    fb_fill_rect(cx - t / 2, cy - sp, t, sp * 2, color);
    fb_fill_rect(cx - sp, cy - t / 2, sp * 2, t, color);
    fb_fill_circle(cx, cy, r, color);
    int gr = r / 3; if (gr < 1) gr = 1;
    fb_fill_circle(cx - r / 3, cy - r / 3, gr, COL(226, 232, 240));
}

static void ms_draw_face(int cx, int cy) {
    fb_fill_circle(cx, cy, 17, COL(250, 204, 21));
    uint32_t dark = COL(30, 41, 59);
    if (ms_over && !ms_won) {
        fb_draw_text(cx - 12, cy - 9, "x", dark, 1);
        fb_draw_text(cx + 4, cy - 9, "x", dark, 1);
        fb_fill_rect(cx - 7, cy + 6, 14, 3, dark);
        fb_fill_rect(cx - 7, cy + 9, 3, 3, dark);
        fb_fill_rect(cx + 4, cy + 9, 3, 3, dark);
    } else if (ms_won) {
        fb_fill_rect(cx - 13, cy - 7, 26, 6, COL(15, 23, 42));
        fb_fill_rect(cx - 6, cy + 6, 12, 3, dark);
    } else {
        fb_fill_circle(cx - 6, cy - 3, 2, dark);
        fb_fill_circle(cx + 6, cy - 3, 2, dark);
        fb_fill_rect(cx - 7, cy + 4, 14, 3, dark);
        fb_fill_rect(cx - 7, cy + 4, 3, 4, dark);
        fb_fill_rect(cx + 4, cy + 4, 3, 4, dark);
    }
}

static void mines_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rounded(cx, cy, cw, ch, 10, COL(100, 116, 139));
    fb_fill_rounded(cx + 12, cy + 10, cw - 24, 70, 12, COL(71, 85, 105));
    fb_draw_text(cx + 24, cy + 14, "MINES", COL(203, 213, 225), 1);
    fb_draw_text(cx + cw - 68, cy + 14, "TIME", COL(203, 213, 225), 1);
    fb_fill_rounded(cx + 20, cy + 31, 66, 38, 8, COL(15, 23, 42));
    fb_fill_rounded(cx + cw - 86, cy + 31, 66, 38, 8, COL(15, 23, 42));
    ms_digit3(cx + 29, cy + 34, MS_MINES - ms_flags, 2);
    int secs = 0;
    if (ms_started) {
        uint32_t now = ms_over ? ms_end_ms : timer_uptime_ms();
        secs = (int)((now - ms_start_ms) / 1000);
        if (secs > 999) secs = 999;
    }
    ms_digit3(cx + cw - 77, cy + 34, secs, 2);
    int fx, fy;
    ms_face_rect(cx, cy, cw, &fx, &fy);
    ms_draw_face(fx + 22, fy + 22);
    if (ms_over) {
        const char *msg = ms_won ? "You win! Click the face to play again."
                                 : "Boom! Click the face to try again.";
        fb_draw_text(cx + (cw - fb_text_width(msg, 1)) / 2, cy + 82, msg, COL(248, 250, 252), 1);
    }
    int gx, gy, cell;
    ms_geom(cx, cy, cw, ch, &gx, &gy, &cell);
    int gap = 3;
    for (int r = 0; r < MS_H; r++)
        for (int c = 0; c < MS_W; c++) {
            int idx = r * MS_W + c;
            int bx = gx + c * (cell + gap), by = gy + r * (cell + gap);
            if (ms_open[idx]) {
                uint32_t bgc = (idx == ms_exploded) ? COL(220, 38, 38) : COL(51, 65, 85);
                fb_fill_rounded(bx, by, cell, cell, 6, bgc);
                if (ms_mine[idx]) {
                    ms_draw_mine(bx + cell / 2, by + cell / 2, cell / 4 > 2 ? cell / 4 : 2, COL(15, 23, 42));
                } else {
                    int n = ms_count(idx);
                    if (n > 0) {
                        char s[2]; s[0] = (char)('0' + n); s[1] = '\0';
                        fb_draw_text(bx + (cell - 8) / 2, by + (cell - 16) / 2, s, MS_NUMCOL[n], 1);
                    }
                }
            } else {
                fb_fill_rounded(bx, by, cell, cell, 6, COL(148, 163, 184));
                fb_fill_rect(bx + 3, by + 3, cell - 6, 3, COL(203, 213, 225));
                if (ms_flag[idx]) {
                    fb_fill_rect(bx + cell / 2 - 1, by + cell / 4, 3, cell / 2, COL(30, 41, 59));
                    for (int i = 0; i < 3; i++) {
                        int fw = cell * 2 / 5 - i * cell / 12;
                        if (fw < 3) fw = 3;
                        fb_fill_rect(bx + cell / 2 + 2, by + cell / 4 + i * (cell / 8 + 1),
                                     fw, cell / 8 > 0 ? cell / 8 : 1, COL(220, 38, 38));
                    }
                } else if (ms_over && !ms_won && ms_mine[idx]) {
                    ms_draw_mine(bx + cell / 2, by + cell / 2, cell / 4 > 2 ? cell / 4 : 2, COL(15, 23, 42));
                }
            }
        }
    int hint_y = gy + MS_H * (cell + gap) + 4;
    if (hint_y < cy + ch - 18) {
        const char *hint = "Left-click: reveal    Right-click: flag";
        fb_draw_text(cx + (cw - fb_text_width(hint, 1)) / 2, hint_y, hint, COL(226, 232, 240), 1);
    }
}

/* ── Notes ── */
#define NOTES_MAX 8192
static char notes_buf[NOTES_MAX];
static int notes_len = 0;
static int notes_pos = 0;
static int notes_scroll = 0;
static int notes_cols_cache = 48;
static int notes_anchor = -1;
static int notes_dragging = 0;
static int notes_find_active = 0;
static char notes_find_buf[32];
static int notes_find_len = 0;
static int notes_find_status = 0; /* 0 idle, 1 found, 2 not found */

static void notes_locate(int pos, int cols, int *line, int *col) {
    int l = 0, c = 0;
    if (pos > notes_len) pos = notes_len;
    for (int i = 0; i < pos; i++) {
        if (notes_buf[i] == '\n') { l++; c = 0; }
        else if (++c >= cols) { l++; c = 0; }
    }
    *line = l; *col = c;
}

static int notes_pos_at(int line, int col, int cols) {
    int l = 0, c = 0;
    if (line < 0) { line = 0; col = 0; }
    for (int i = 0; i <= notes_len; i++) {
        if (l == line && c == col) return i;
        if (l == line && c < col && (i == notes_len || notes_buf[i] == '\n')) return i;
        if (i == notes_len) break;
        if (notes_buf[i] == '\n') { l++; c = 0; }
        else if (++c >= cols) { l++; c = 0; }
    }
    return notes_len;
}

static void notes_insert(char ch) {
    if (notes_len >= NOTES_MAX - 1) return;
    for (int i = notes_len; i > notes_pos; i--) notes_buf[i] = notes_buf[i - 1];
    notes_buf[notes_pos++] = ch;
    notes_len++;
}

/* ── clipboard (shared by Notes / Terminal / Sky AI / Files input) ── */
static char clipboard_buf[512];
static int clipboard_len = 0;
static void clipboard_copy(const char *s, int n) {
    if (n > 511) n = 511;
    if (n < 0) n = 0;
    for (int i = 0; i < n; i++) clipboard_buf[i] = s[i];
    clipboard_buf[n] = '\0';
    clipboard_len = n;
}
static int notes_sel_range(int *lo, int *hi) {
    if (notes_anchor < 0 || notes_anchor == notes_pos) return 0;
    *lo = notes_anchor < notes_pos ? notes_anchor : notes_pos;
    *hi = notes_anchor < notes_pos ? notes_pos : notes_anchor;
    return 1;
}
static void notes_delete_range(int lo, int hi) {
    int span = hi - lo;
    if (span <= 0) return;
    for (int i = lo; i + span < notes_len; i++) notes_buf[i] = notes_buf[i + span];
    notes_len -= span;
    notes_pos = lo;
    notes_anchor = -1;
}
static int notes_pos_from_xy(int mx, int my) {
    Window *w = &g_windows[APP_NOTES];
    int cx = w->x + 2, cy = w->y + TITLE_H, cw = w->w - 4;
    int cols = (cw - 32) / 8;
    if (cols < 8) cols = 8;
    int line = notes_scroll + (my - (cy + 14)) / 18;
    int col = (mx - (cx + 16)) / 8;
    if (line < 0) line = 0;
    if (col < 0) col = 0;
    return notes_pos_at(line, col, cols);
}
static void notes_clipboard_key(int c) {
    int slo, shi;
    if (c == KEY_CTRL_C) {
        if (notes_sel_range(&slo, &shi)) clipboard_copy(notes_buf + slo, shi - slo);
        else clipboard_copy(notes_buf, notes_len);
    } else if (c == KEY_CTRL_X) {
        if (notes_sel_range(&slo, &shi)) {
            clipboard_copy(notes_buf + slo, shi - slo);
            notes_delete_range(slo, shi);
        }
    } else if (c == KEY_CTRL_V) {
        for (int i = 0; i < clipboard_len; i++) {
            char ch = clipboard_buf[i];
            if (ch == '\r') continue;
            if (ch < 32 && ch != '\n') continue;
            notes_insert(ch);
        }
        notes_anchor = -1;
    }
}

static void notes_find_open(void) {
    int slo, shi;
    notes_find_buf[0] = '\0';
    notes_find_len = 0;
    notes_find_status = 0;
    if (notes_sel_range(&slo, &shi)) {
        int n = shi - slo;
        if (n > 31) n = 31;
        for (int i = 0; i < n; i++) notes_find_buf[i] = notes_buf[slo + i];
        notes_find_buf[n] = '\0';
        notes_find_len = n;
    }
    notes_find_active = 1;
}
static void notes_find_next(void) {
    int q = notes_find_len;
    if (q <= 0) return;
    int slo, shi;
    int from = notes_sel_range(&slo, &shi) ? shi : notes_pos;
    for (int pass = 0; pass < 2; pass++) {
        int lo = pass == 0 ? from : 0;
        int hi = pass == 0 ? notes_len - q : from - q;
        if (hi < lo) continue;
        for (int i = lo; i <= hi; i++) {
            int j = 0;
            while (j < q && notes_buf[i + j] == notes_find_buf[j]) j++;
            if (j == q) {
                notes_anchor = i;
                notes_pos = i + q;
                notes_find_status = 1;
                return;
            }
        }
    }
    notes_find_status = 2;
}
static void notes_find_key(int c) {
    if (c == '\n') { notes_find_next(); return; }
    if (c == '\b') {
        if (notes_find_len > 0) notes_find_buf[--notes_find_len] = '\0';
        notes_find_status = 0;
        return;
    }
    if (c >= 32 && c < 127 && notes_find_len < 31) {
        notes_find_buf[notes_find_len++] = (char)c;
        notes_find_buf[notes_find_len] = '\0';
        notes_find_status = 0;
    }
}

static void notes_key(int c) {
    if (c == KEY_LEFT || c == KEY_RIGHT || c == KEY_UP || c == KEY_DOWN) notes_anchor = -1;
    if (c == KEY_LEFT) { if (notes_pos > 0) notes_pos--; return; }
    if (c == KEY_RIGHT) { if (notes_pos < notes_len) notes_pos++; return; }
    if (c == KEY_UP || c == KEY_DOWN) {
        int line, col;
        notes_locate(notes_pos, notes_cols_cache, &line, &col);
        notes_pos = notes_pos_at(line + (c == KEY_UP ? -1 : 1), col, notes_cols_cache);
        return;
    }
    if (c == '\b') {
        int slo, shi;
        if (notes_sel_range(&slo, &shi)) { notes_delete_range(slo, shi); return; }
        if (notes_pos <= 0) return;
        for (int i = notes_pos - 1; i < notes_len - 1; i++) notes_buf[i] = notes_buf[i + 1];
        notes_pos--;
        notes_len--;
        return;
    }
    if (c == '\n' || (c >= 32 && c < 127)) {
        int slo, shi;
        if (notes_sel_range(&slo, &shi)) notes_delete_range(slo, shi);
        notes_insert((char)c);
    }
}

static void notes_click(int mx, int my) {
    notes_pos = notes_pos_from_xy(mx, my);
    notes_anchor = notes_pos;
    notes_dragging = 1;
    g_need_render = 1;
}

static void notes_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rounded(cx, cy, cw, ch, 10, COL(15, 23, 42));
    int cols = (cw - 32) / 8;
    if (cols < 8) cols = 8;
    notes_cols_cache = cols;
    int rows = (ch - 64) / 18;
    if (rows < 1) rows = 1;
    int cur_line, cur_col;
    notes_locate(notes_pos, cols, &cur_line, &cur_col);
    if (cur_line < notes_scroll) notes_scroll = cur_line;
    if (cur_line >= notes_scroll + rows) notes_scroll = cur_line - rows + 1;
    int total_line, tmp_col;
    notes_locate(notes_len, cols, &total_line, &tmp_col);
    if (notes_scroll > total_line) notes_scroll = total_line;

    if (cur_line >= notes_scroll && cur_line < notes_scroll + rows) {
        int ly = cy + 12 + (cur_line - notes_scroll) * 18;
        fb_blend_rect(cx + 8, ly - 2, cw - 16, 18, COL(56, 189, 248), 28);
    }
    if (notes_len == 0) {
        fb_draw_text(cx + 16, cy + 14, "Start typing... (arrow keys move, Backspace deletes)", COL(100, 116, 139), 1);
    } else {
        int l = 0, c = 0;
        for (int i = 0; i < notes_len; i++) {
            char nc = notes_buf[i];
            if (nc == '\n') { l++; c = 0; continue; }
            if (l >= notes_scroll && l < notes_scroll + rows) {
                int slo2, shi2;
                if (notes_sel_range(&slo2, &shi2) && i >= slo2 && i < shi2)
                    fb_fill_rect(cx + 16 + c * 8, cy + 12 + (l - notes_scroll) * 18, 8, 16, COL(37, 99, 235));
                fb_draw_char(cx + 16 + c * 8, cy + 14 + (l - notes_scroll) * 18, nc, COL(226, 232, 240), 1);
            }
            if (++c >= cols) { l++; c = 0; }
        }
    }
    {
        int cxp = cx + 16 + cur_col * 8;
        int cyp = cy + 14 + (cur_line - notes_scroll) * 18;
        fb_fill_rect(cxp, cyp + 15, 8, 2, COL(56, 189, 248));
    }
    if (notes_find_active) {
        int fy = cy + ch - 54;
        fb_fill_rounded(cx + 6, fy, cw - 12, 22, 8, COL(30, 41, 59));
        fb_draw_text(cx + 14, fy + 5, "Find:", COL(147, 197, 253), 1);
        int fx = cx + 14 + fb_text_width("Find:", 1) + 8;
        fb_draw_text(fx, fy + 5, notes_find_buf, COL(226, 232, 240), 1);
        fb_fill_rect(fx + fb_text_width(notes_find_buf, 1) + 2, fy + 4, 8, 12, COL(56, 189, 248));
        const char *fst = notes_find_status == 1 ? "found (Enter = next)" : (notes_find_status == 2 ? "not found" : "Enter finds, Esc closes");
        fb_draw_text(cx + cw - 14 - fb_text_width(fst, 1), fy + 5, fst, COL(100, 116, 139), 1);
    }
    int sy = cy + ch - 26;
    fb_fill_rounded(cx + 6, sy, cw - 12, 20, 8, COL(30, 41, 59));
    char sb[64];
    char nb[12];
    kstrcpy(sb, "Ln ");
    fmt_u32(nb, (unsigned)(cur_line + 1));
    kstrcat(sb, nb);
    kstrcat(sb, ", Col ");
    fmt_u32(nb, (unsigned)(cur_col + 1));
    kstrcat(sb, nb);
    fb_draw_text(cx + 14, sy + 4, sb, COL(148, 163, 184), 1);
    {
        int slo3, shi3;
        if (notes_sel_range(&slo3, &shi3)) {
            kstrcpy(sb, "Selected ");
            fmt_u32(nb, (unsigned)(shi3 - slo3));
            kstrcat(sb, nb);
            kstrcat(sb, " chars - Ctrl+C copy, Ctrl+X cut");
        } else {
            int words3 = 0, inw3 = 0;
            for (int wi = 0; wi < notes_len; wi++) {
                char wc = notes_buf[wi];
                int sp3 = (wc == ' ' || wc == '\n' || wc == '\t' || wc == '\r');
                if (!sp3 && !inw3) words3++;
                inw3 = !sp3;
            }
            fmt_u32(nb, (unsigned)notes_len);
            kstrcpy(sb, nb);
            kstrcat(sb, " chars, ");
            fmt_u32(nb, (unsigned)words3);
            kstrcat(sb, nb);
            kstrcat(sb, " words");
        }
    }
    fb_draw_text(cx + cw - 14 - fb_text_width(sb, 1), sy + 4, sb, COL(148, 163, 184), 1);
}

/* ── app dispatch ── */
/* ── Clock: stopwatch + countdown timer ── */
static int clk_mode = 0; /* 0 stopwatch, 1 timer, 2 alarm */
static int clk_al_h = 7, clk_al_m = 30;
static int clk_al_armed = 0, clk_al_ringing = 0, clk_al_inited = 0;
static int clk_al_last_sig = -1;
static uint32_t clk_al_last_beep = 0;
static int days_from_civil(int y, int m, int d); /* fwd: defined with the desktop widget */
static int clk_sw_running = 0;
static uint32_t clk_sw_start = 0, clk_sw_accum = 0;
static uint32_t clk_laps[6];
static int clk_laps_n = 0;
static int clk_tm_preset = 300;
static int clk_tm_running = 0, clk_tm_done = 0;
static uint32_t clk_tm_end = 0;

static uint32_t clk_sw_elapsed(void) {
    return clk_sw_accum + (clk_sw_running ? timer_uptime_ms() - clk_sw_start : 0);
}
static int clk_tm_remaining(void) {
    if (clk_tm_done) return 0;
    if (!clk_tm_running) return clk_tm_preset;
    uint32_t now = timer_uptime_ms();
    if (now >= clk_tm_end) return 0;
    return (int)((clk_tm_end - now + 999) / 1000);
}
static int clock_is_running(void) {
    return clk_sw_running || (clk_tm_running && !clk_tm_done) || clk_al_ringing;
}
static void ui_beep(uint32_t freq, int ms) {
    uint16_t div = (uint16_t)(1193182u / freq);
    uint32_t t0;
    outb(0x43, 0xB6);
    outb(0x42, (uint8_t)(div & 0xFF));
    outb(0x42, (uint8_t)(div >> 8));
    outb(0x61, (uint8_t)(inb(0x61) | 0x03));
    t0 = timer_uptime_ms();
    while ((int)(timer_uptime_ms() - t0) < ms) { }
    outb(0x61, (uint8_t)(inb(0x61) & 0xFC));
}
static void clk_beep(void) { ui_beep(880, 150); }
static void clk_tick(void) {
    if (clk_tm_running && !clk_tm_done && timer_uptime_ms() >= clk_tm_end) {
        clk_tm_running = 0;
        clk_tm_done = 1;
        clk_beep();
        g_need_render = 1;
    }
    if (clk_al_armed && !clk_al_ringing) {
        sky_time_t tt; rtc_now(&tt);
        int sig = days_from_civil(tt.year, tt.month, tt.day) * 1440 + tt.hour * 60 + tt.minute;
        if (sig != clk_al_last_sig && tt.hour == clk_al_h && tt.minute == clk_al_m) {
            clk_al_ringing = 1;
            clk_al_last_beep = 0;
            g_need_render = 1;
        }
    }
    if (clk_al_ringing) {
        uint32_t now2 = timer_uptime_ms();
        if (now2 - clk_al_last_beep >= 900) {
            clk_al_last_beep = now2;
            ui_beep(880, 130);
            ui_beep(1175, 130);
            g_need_render = 1;
        }
    }
}
static void clk_al_toggle(void) {
    if (clk_al_ringing) {
        sky_time_t tt; rtc_now(&tt);
        clk_al_last_sig = days_from_civil(tt.year, tt.month, tt.day) * 1440 + tt.hour * 60 + tt.minute;
        clk_al_ringing = 0;
        clk_al_armed = 0;
    } else {
        clk_al_armed = !clk_al_armed;
    }
    g_need_render = 1;
}
static void clk_al_snooze(void) {
    if (!clk_al_ringing) return;
    int tot = clk_al_h * 60 + clk_al_m + 5;   /* ring again in 5 minutes */
    clk_al_h = (tot / 60) % 24;
    clk_al_m = tot % 60;
    clk_al_ringing = 0;
    clk_al_armed = 1;
    clk_al_last_sig = -1;
    g_need_render = 1;
}
static void clk_sw_toggle(void) {
    if (clk_sw_running) { clk_sw_accum += timer_uptime_ms() - clk_sw_start; clk_sw_running = 0; }
    else { clk_sw_start = timer_uptime_ms(); clk_sw_running = 1; }
}
static void clk_sw_reset(void) { clk_sw_running = 0; clk_sw_accum = 0; clk_laps_n = 0; }
static void clk_tm_toggle(void) {
    if (clk_tm_done) { clk_tm_done = 0; clk_tm_running = 0; return; }
    if (clk_tm_running) { clk_tm_preset = clk_tm_remaining(); clk_tm_running = 0; }
    else { clk_tm_end = timer_uptime_ms() + (uint32_t)clk_tm_preset * 1000u; clk_tm_running = 1; }
}
static void clock_key(int c) {
    if (c == ' ' || c == '\n') {
        if (clk_mode == 0) clk_sw_toggle();
        else if (clk_mode == 1) clk_tm_toggle();
        else clk_al_toggle();
    } else if (c == 'l' || c == 'L') {
        if (clk_mode == 0 && clk_sw_running && clk_laps_n < 6) clk_laps[clk_laps_n++] = clk_sw_elapsed();
    } else if (c == 'r' || c == 'R') {
        if (clk_mode == 0) clk_sw_reset();
        else if (clk_mode == 1) { clk_tm_done = 0; clk_tm_running = 0; }
        else { clk_al_armed = 0; clk_al_ringing = 0; g_need_render = 1; }
    } else if (clk_mode == 2) {
        if (c == '+') clk_al_m = (clk_al_m + 1) % 60;
        else if (c == '-') clk_al_m = (clk_al_m + 59) % 60;
        else if (c == 'h') clk_al_h = (clk_al_h + 1) % 24;
        else if (c == 'H') clk_al_h = (clk_al_h + 23) % 24;
        else if ((c == 's' || c == 'S') && clk_al_ringing) clk_al_snooze();
        else return;
        g_need_render = 1;
    }
}
static void clk_put2(char *b, int *p, int v) {
    if (v < 0) v = 0;
    if (v > 99) v = 99;
    b[(*p)++] = (char)('0' + v / 10);
    b[(*p)++] = (char)('0' + v % 10);
}
static void clk_fmt_sw(char *b, uint32_t ms) {
    int p = 0;
    clk_put2(b, &p, (int)(ms / 60000u)); b[p++] = ':';
    clk_put2(b, &p, (int)((ms / 1000u) % 60u)); b[p++] = ':';
    clk_put2(b, &p, (int)((ms / 10u) % 100u));
    b[p] = '\0';
}
static void clk_fmt_ms2(char *b, int total_s) {
    int p = 0;
    clk_put2(b, &p, total_s / 60); b[p++] = ':';
    clk_put2(b, &p, total_s % 60);
    b[p] = '\0';
}
static void clock_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rounded(cx, cy, cw, ch, 10, COL(15, 23, 42));
    for (int i = 0; i < 3; i++) {
        int tx = cx + 16 + i * 118;
        uint32_t bg = (clk_mode == i) ? g_accent : COL(51, 65, 85);
        const char *s = i == 0 ? "Stopwatch" : (i == 1 ? "Timer" : "Alarm");
        fb_fill_rounded(tx, cy + 14, 110, 30, 10, bg);
        fb_draw_text(tx + (110 - fb_text_width(s, 1)) / 2, cy + 21, s, COL(248, 250, 252), 1);
    }
    char buf[16];
    if (clk_mode == 0) clk_fmt_sw(buf, clk_sw_elapsed());
    else if (clk_mode == 1) clk_fmt_ms2(buf, clk_tm_remaining());
    else { int p2 = 0; clk_put2(buf, &p2, clk_al_h); buf[p2++] = ':'; clk_put2(buf, &p2, clk_al_m); buf[p2] = '\0'; }
    {
        int tw = fb_text_width(buf, 3);
        uint32_t col = COL(248, 250, 252);
        if (clk_mode == 1 && clk_tm_done) col = COL(248, 113, 113);
        if (clk_mode == 2 && clk_al_ringing && ((timer_uptime_ms() / 450) & 1)) col = COL(248, 113, 113);
        fb_draw_text(cx + (cw - tw) / 2, cy + 64, buf, col, 3);
    }
    if (clk_mode == 0) {
        const char *lab[3];
        lab[0] = clk_sw_running ? "Pause" : "Start";
        lab[1] = "Lap";
        lab[2] = "Reset";
        for (int i = 0; i < 3; i++) {
            int bx = cx + 16 + i * 120;
            uint32_t bg = i == 0 ? g_accent : COL(51, 65, 85);
            fb_fill_rounded(bx, cy + 140, 108, 36, 10, bg);
            fb_draw_text(bx + (108 - fb_text_width(lab[i], 1)) / 2, cy + 150, lab[i], COL(255, 255, 255), 1);
        }
        for (int i = 0; i < clk_laps_n; i++) {
            char lb[40];
            char tb[16];
            char nb[8];
            uint32_t cur = clk_laps[i];
            uint32_t prev = i ? clk_laps[i - 1] : 0;
            kstrcpy(lb, "Lap ");
            fmt_u32(nb, (unsigned)(i + 1));
            kstrcat(lb, nb);
            clk_fmt_sw(tb, cur - prev);
            kstrcat(lb, "   ");
            kstrcat(lb, tb);
            fb_draw_text(cx + 20, cy + 192 + i * 20, lb, COL(148, 163, 184), 1);
        }
    } else if (clk_mode == 1) {
        static const int PRESETS[4] = {30, 60, 300, 600};
        static const char *PLAB[4] = {"0:30", "1:00", "5:00", "10:00"};
        for (int i = 0; i < 4; i++) {
            int bx = cx + 16 + i * 92;
            uint32_t bg = (clk_tm_preset == PRESETS[i] && !clk_tm_running) ? g_accent : COL(51, 65, 85);
            fb_fill_rounded(bx, cy + 140, 84, 32, 10, bg);
            fb_draw_text(bx + (84 - fb_text_width(PLAB[i], 1)) / 2, cy + 148, PLAB[i], COL(255, 255, 255), 1);
        }
        const char *lab = clk_tm_done ? "Dismiss" : (clk_tm_running ? "Pause" : "Start");
        fb_fill_rounded(cx + 16, cy + 186, 160, 38, 10, g_accent);
        fb_draw_text(cx + 16 + (160 - fb_text_width(lab, 1)) / 2, cy + 197, lab, COL(255, 255, 255), 1);
        int bw = cw - 32;
        fb_fill_rounded(cx + 16, cy + 244, bw, 14, 7, COL(51, 65, 85));
        if (clk_tm_preset > 0) {
            int frac = clk_tm_remaining() * bw / clk_tm_preset;
            if (frac > bw) frac = bw;
            if (frac > 0)
                fb_fill_rounded(cx + 16, cy + 244, frac, 14, 7,
                                clk_tm_done ? COL(248, 113, 113) : g_accent);
        }
        if (clk_tm_done)
            fb_draw_text(cx + 20, cy + 268, "Time's up!", COL(248, 113, 113), 1);
    } else {
        /* alarm: H/M steppers, set button, status line */
        const char *slab[4] = { "H-", "H+", "M-", "M+" };
        for (int i = 0; i < 4; i++) {
            int bx = cx + 16 + i * 92;
            fb_fill_rounded(bx, cy + 140, 84, 36, 10, COL(51, 65, 85));
            fb_draw_text(bx + (84 - fb_text_width(slab[i], 1)) / 2, cy + 154, slab[i], COL(248, 250, 252), 1);
        }
        if (clk_al_ringing) {
            fb_fill_rounded(cx + 16, cy + 190, 96, 38, 10, g_accent);
            fb_draw_text(cx + 16 + (96 - fb_text_width("Snooze", 1)) / 2, cy + 201, "Snooze", COL(255, 255, 255), 1);
            fb_fill_rounded(cx + 120, cy + 190, 96, 38, 10, COL(220, 38, 38));
            fb_draw_text(cx + 120 + (96 - fb_text_width("Dismiss", 1)) / 2, cy + 201, "Dismiss", COL(255, 255, 255), 1);
        } else {
            const char *lab2 = clk_al_armed ? "Disarm" : "Set alarm";
            fb_fill_rounded(cx + 16, cy + 190, 200, 38, 10, g_accent);
            fb_draw_text(cx + 16 + (200 - fb_text_width(lab2, 1)) / 2, cy + 201, lab2, COL(255, 255, 255), 1);
        }
        {
            char st[48];
            if (clk_al_ringing) kstrcpy(st, "Alarm ringing!");
            else if (clk_al_armed) {
                sky_time_t tt; rtc_now(&tt);
                int diff = (clk_al_h * 60 + clk_al_m) - (tt.hour * 60 + tt.minute);
                if (diff <= 0) diff += 1440;
                kstrcpy(st, "Armed - rings in ");
                char nb[8];
                fmt_u32(nb, (unsigned)(diff >= 60 ? diff / 60 : diff));
                kstrcat(st, nb);
                kstrcat(st, diff >= 60 ? " h" : " min");
            } else kstrcpy(st, "Alarm off");
            fb_draw_text(cx + 20, cy + 244, st, clk_al_ringing ? COL(248, 113, 113) : COL(148, 163, 184), 1);
        }
    }
    {
        const char *hint = clk_mode == 0 ? "Space: start/stop   L: lap   R: reset"
                       : clk_mode == 1 ? "Space: start/pause   R: reset"
                                       : "Space: set/dismiss  S: snooze  + -: min  h: hour";
        fb_draw_text(cx + (cw - fb_text_width(hint, 1)) / 2, cy + ch - 24, hint, COL(100, 116, 139), 1);
    }
}
static void clock_click(int mx, int my) {
    Window *w = &g_windows[APP_CLOCK];
    int cx = w->x + 2, cy = w->y + TITLE_H;
    for (int i = 0; i < 3; i++) {
        int tx = cx + 16 + i * 118;
        if (point_in(mx, my, tx, cy + 14, 110, 30)) {
            clk_mode = i;
            if (i == 2 && !clk_al_inited) {
                sky_time_t tt; rtc_now(&tt);
                int tot = tt.hour * 60 + tt.minute + 1;
                clk_al_h = (tot / 60) % 24;
                clk_al_m = tot % 60;
                clk_al_inited = 1;
            }
            g_need_render = 1;
            return;
        }
    }
    if (clk_mode == 0) {
        for (int i = 0; i < 3; i++) {
            int bx = cx + 16 + i * 120;
            if (point_in(mx, my, bx, cy + 140, 108, 36)) {
                if (i == 0) clk_sw_toggle();
                else if (i == 1) clock_key('l');
                else clk_sw_reset();
                g_need_render = 1;
                return;
            }
        }
    } else if (clk_mode == 1) {
        static const int PRESETS[4] = {30, 60, 300, 600};
        for (int i = 0; i < 4; i++) {
            int bx = cx + 16 + i * 92;
            if (point_in(mx, my, bx, cy + 140, 84, 32)) {
                clk_tm_preset = PRESETS[i];
                clk_tm_running = 0;
                clk_tm_done = 0;
                g_need_render = 1;
                return;
            }
        }
        if (point_in(mx, my, cx + 16, cy + 186, 160, 38)) {
            clk_tm_toggle();
            g_need_render = 1;
        }
    } else {
        for (int i = 0; i < 4; i++) {
            int bx = cx + 16 + i * 92;
            if (point_in(mx, my, bx, cy + 140, 84, 36)) {
                if (i == 0) clk_al_h = (clk_al_h + 23) % 24;
                else if (i == 1) clk_al_h = (clk_al_h + 1) % 24;
                else if (i == 2) clk_al_m = (clk_al_m + 59) % 60;
                else clk_al_m = (clk_al_m + 1) % 60;
                g_need_render = 1;
                return;
            }
        }
        if (point_in(mx, my, cx + 16, cy + 190, 200, 38)) {
            if (clk_al_ringing && mx < cx + 16 + 100) clk_al_snooze();
            else clk_al_toggle();
            g_need_render = 1;
        }
    }
}

/* ── Sky Store ── */
typedef struct { const char *name; const char *desc; const char *size; const char *mono; uint32_t color; int app; } StoreItem;
static const StoreItem STORE_ITEMS[8] = {
    { "Sky Pets", "A tiny desktop pet", "1.2 MB", "Pe", COL(236, 72, 153), -1 },
    { "Sky Racer", "Pocket highway racing", "4.8 MB", "Ra", COL(220, 38, 38), -1 },
    { "Pixel Quest", "Bite-size retro RPG", "6.1 MB", "PQ", COL(124, 58, 237), APP_MINES },
    { "Rainy Days", "Weather, beautifully", "0.8 MB", "Rd", COL(2, 132, 199), -1 },
    { "Sky Chess", "Chess vs the CPU", "2.4 MB", "Ch", COL(101, 67, 33), -1 },
    { "Wave Rider", "Lo-fi focus player", "3.3 MB", "Wr", COL(13, 148, 136), -1 },
    { "Todo Sky", "Syncing task lists", "0.5 MB", "To", COL(234, 179, 8), APP_NOTES },
    { "Sky Paint+", "Layers + pro brushes", "5.0 MB", "P+", COL(219, 39, 119), APP_PAINT },
};
static uint8_t store_owned[8];
static int store_btn_x[8], store_btn_y[8];
static uint32_t store_dl_at[8];   /* RTC second when the download started */
static uint8_t store_busy[8];   /* download in progress */
static uint8_t store_dlf[8];    /* frames drawn while downloading (progress floor) */
static uint32_t store_now_sec(void) {
    sky_time_t tt; rtc_now(&tt);
    return (uint32_t)(days_from_civil(tt.year, tt.month, tt.day) * 86400 +
                      tt.hour * 3600 + tt.minute * 60 + tt.second);
}
static char store_status[64] = "Tap GET to install - installed apps OPEN";

static void store_draw(Window *w, int cx, int cy, int cw, int ch) {
    (void)w;
    fb_fill_rounded(cx, cy, cw, ch, 10, COL(248, 250, 252));
    fb_fill_rounded_gradient(cx, cy, cw, 46, 10, COL(99, 102, 241), COL(59, 70, 193));
    fb_fill_rect(cx, cy + 36, cw, 10, COL(79, 90, 224));
    fb_draw_text(cx + 16, cy + 10, "Sky Store", COL(255, 255, 255), 2);
    {
        char hb[48];
        char nb[12];
        int owned = 0;
        for (int i = 0; i < 8; i++) if (store_owned[i]) owned++;
        kstrcpy(hb, "Featured apps - ");
        fmt_u32(nb, (unsigned)owned);
        kstrcat(hb, nb);
        kstrcat(hb, " of 8 installed");
        fb_draw_text(cx + cw - 16 - fb_text_width(hb, 1), cy + 18, hb, COL(199, 210, 254), 1);
    }
    int card_w = (cw - 36) / 2;
    int card_h = 74;
    for (int i = 0; i < 8; i++) {
        int col = i % 2, row = i / 2;
        int bx = cx + 12 + col * (card_w + 12);
        int by = cy + 60 + row * (card_h + 12);
        if (by + card_h > cy + ch - 34) break;
        const StoreItem *it = &STORE_ITEMS[i];
        fb_fill_rounded(bx, by, card_w, card_h, 12, COL(255, 255, 255));
        fb_fill_rounded(bx + 12, by + 14, 44, 44, 12, it->color);
        fb_draw_text(bx + 12 + (44 - fb_text_width(it->mono, 2)) / 2, by + 28, it->mono, COL(255, 255, 255), 2);
        fb_draw_text(bx + 68, by + 12, it->name, COL(15, 23, 42), 1);
        dtext(bx + 68, by + 30, it->desc, COL(100, 116, 139), 1, bx + 68, card_w - 76);
        fb_draw_text(bx + 68, by + 58, it->size, COL(148, 163, 184), 1);
        int isown = store_owned[i];
        char dlbuf[8];
        const char *blab = 0;
        uint32_t bbg = 0, bfg = 0;
        int bw = 56;
        if (store_busy[i]) {
            if (store_dlf[i] < 250) store_dlf[i]++;
            unsigned p = (store_now_sec() - store_dl_at[i]) * 100u / 3u;   /* ~3 s download */
            unsigned pf = (unsigned)store_dlf[i] * 2u;
            if (pf > p) p = pf;
            if (p >= 100) {
                store_busy[i] = 0;
                store_owned[i] = 1;
                isown = 1;
                ui_beep(990, 60);
                kstrcpy(store_status, "Installed ");
                kstrcat(store_status, it->name);
            } else {
                char nb2[8];
                fmt_u32(nb2, p);
                kstrcpy(dlbuf, nb2);
                kstrcat(dlbuf, "%");
                blab = dlbuf;
                bw = 84;
                bbg = COL(199, 210, 254);
                bfg = COL(49, 46, 129);
            }
        }
        if (!blab) {
            if (isown) {
                blab = it->app >= 0 ? "OPEN" : "Installed";
                bw = 84;
                bbg = it->app >= 0 ? COL(99, 102, 193) : COL(187, 247, 208);
                bfg = it->app >= 0 ? COL(255, 255, 255) : COL(22, 101, 52);
            } else {
                blab = "GET";
                bw = 56;
                bbg = COL(99, 102, 241);
                bfg = COL(255, 255, 255);
            }
        }
        int btnx = bx + card_w - 12 - bw;
        int btny = by + card_h - 34;
        fb_fill_rounded(btnx, btny, bw, 24, 12, bbg);
        fb_draw_text(btnx + (bw - fb_text_width(blab, 1)) / 2, btny + 7, blab, bfg, 1);
        store_btn_x[i] = btnx;
        store_btn_y[i] = btny;
    }
    {
        int sy3 = cy + ch - 28;
        fb_fill_rounded(cx + 6, sy3, cw - 12, 22, 8, COL(241, 245, 249));
        fb_draw_text(cx + 14, sy3 + 6, store_status, COL(100, 116, 139), 1);
    }
}
static void store_click(int mx, int my) {
    for (int i = 0; i < 8; i++) {
        int bw = (store_owned[i] || store_busy[i]) ? 84 : 56;
        if (point_in(mx, my, store_btn_x[i], store_btn_y[i], bw, 24)) {
            if (store_busy[i]) {
                kstrcpy(store_status, "Downloading ");
                kstrcat(store_status, STORE_ITEMS[i].name);
                kstrcat(store_status, "...");
            } else if (!store_owned[i]) {
                store_busy[i] = 1;
                store_dl_at[i] = store_now_sec();
                store_dlf[i] = 0;
                ui_beep(660, 50);
                kstrcpy(store_status, "Downloading ");
                kstrcat(store_status, STORE_ITEMS[i].name);
                kstrcat(store_status, "...");
            } else if (STORE_ITEMS[i].app >= 0) {
                launch_app(STORE_ITEMS[i].app);
                kstrcpy(store_status, "Launching ");
                kstrcat(store_status, STORE_ITEMS[i].name);
                kstrcat(store_status, "...");
            } else {
                kstrcpy(store_status, STORE_ITEMS[i].name);
                kstrcat(store_status, " is installed (demo app)");
            }
            g_need_render = 1;
            return;
        }
    }
}

static void app_content_draw(Window *w, int cx, int cy, int cw, int ch) {
    switch (w->type) {
        case APP_TERMINAL: term_draw(w, cx, cy, cw, ch); break;
        case APP_FILES: files_draw(w, cx, cy, cw, ch); break;
        case APP_SKYAI: ai_draw(w, cx, cy, cw, ch); break;
        case APP_PAINT: paint_draw(w, cx, cy, cw, ch); break;
        case APP_MONITOR: monitor_draw(w, cx, cy, cw, ch); break;
        case APP_SETTINGS: settings_draw(w, cx, cy, cw, ch); break;
        case APP_CALC: calc_draw(w, cx, cy, cw, ch); break;
        case APP_MINES: mines_draw(w, cx, cy, cw, ch); break;
        case APP_NOTES: notes_draw(w, cx, cy, cw, ch); break;
        case APP_CLOCK: clock_draw(w, cx, cy, cw, ch); break;
        case APP_STORE: store_draw(w, cx, cy, cw, ch); break;
        default: about_draw(w, cx, cy, cw, ch); break;
    }
}

static void app_content_click(int type, int mx, int my) {
    switch (type) {
        case APP_FILES: files_click(mx, my); break;
        case APP_SETTINGS: settings_click(mx, my); break;
        case APP_PAINT: paint_click(mx, my); break;
        case APP_CALC: calc_click(mx, my); break;
        case APP_MINES: mines_click(mx, my); break;
        case APP_NOTES: notes_click(mx, my); break;
        case APP_TERMINAL: term_click(mx, my); break;
        case APP_CLOCK: clock_click(mx, my); break;
        case APP_STORE: store_click(mx, my); break;
        default: break;
    }
}

/* ── scene rendering ── */
static void draw_wallpaper(void) {
    const Theme *th = &THEMES[theme_idx];
    int w = g_fw, h = g_fh;
    uint32_t mid = lerp_color(th->top, th->glow, 35);
    for (int y = 0; y < h; y++) {
        int tt = y * 100 / (h > 1 ? h - 1 : 1);
        uint32_t c = tt < 55 ? lerp_color(th->top, mid, tt * 255 / 55)
                             : lerp_color(mid, th->bot, (tt - 55) * 255 / 45);
        fb_fill_rect(0, y, w, 1, c);
    }
    fb_blend_circle_soft((int)(w * 0.72), (int)(h * 0.20), (int)(w * 0.15), th->accent, 72);
    fb_blend_circle_soft((int)(w * 0.14), (int)(h * 0.64), (int)(w * 0.19), th->glow, 56);
    if (theme_idx == 0) {
        /* aurora ribbons: three translucent bands waving across the sky.
         * The centreline is a 3-tap-smoothed triangle wave so the ribbon
         * bends like cloth instead of folding like paper, and the soft
         * quadratic alpha falloff (9 slices) hides the strata. */
        static const uint32_t band_col[3] = { COL(52, 211, 153), COL(56, 189, 248), COL(167, 139, 250) };
        for (int b = 0; b < 3; b++) {
            int base_y = h * (12 + b * 7) / 100;
            int half_h = h * (34 - b * 6) / 1000 + 8;
            for (int bx = 0; bx < w; bx += 6) {
                int wave = 0;
                for (int tap = -1; tap <= 1; tap++) {
                    int xx = bx + tap * 14 + b * 91;
                    int p1 = xx & 511;
                    int w1 = p1 < 256 ? p1 : 511 - p1;
                    int p2 = (xx + b * 173) & 255;
                    int w2 = p2 < 128 ? p2 : 255 - p2;
                    wave += (w1 - 128) * h / 2600 + (w2 - 64) * h / 5200;
                }
                int cyy = base_y + wave / 3;
                int p2b = (bx + b * 173) & 255;
                int w2b = p2b < 128 ? p2b : 255 - p2b;
                int hh2 = half_h - half_h / 4 + w2b * half_h / 256;
                for (int s2 = 0; s2 < 9; s2++) {
                    int d2 = s2 >= 4 ? s2 - 4 : 4 - s2;
                    int a2 = 30 - d2 * d2 * 30 / 16;
                    if (a2 <= 0) continue;
                    fb_blend_rect(bx, cyy - hh2 + s2 * hh2 / 4, 6, hh2 / 4 + 1, band_col[b], a2);
                }
            }
        }
    }
    if (th->sun) {
        /* setting sun low over the ridges (Sunset theme) */
        int sunx = (int)(w * 0.84), suny = (int)(h * 0.70), sunr = h / 26;
        if (sunr > 4) {
            fb_blend_circle_soft(sunx, suny, sunr * 4, COL(251, 146, 60), 84);
            fb_blend_circle_soft(sunx, suny, sunr * 2, COL(251, 191, 36), 70);
            fb_fill_circle(sunx, suny, sunr, COL(253, 224, 171));
            fb_fill_circle(sunx, suny - sunr / 4, sunr * 2 / 3, COL(254, 243, 199));
        }
    } else {
        /* moon with halo and craters */
        int moonx = (int)(w * 0.85), moony = (int)(h * 0.27), moonr = h / 24;
        if (moonr > 4) {
            fb_blend_circle_soft(moonx, moony, moonr * 3, COL(255, 255, 255), 24);
            fb_fill_circle(moonx, moony, moonr, COL(241, 245, 249));
            fb_fill_circle(moonx - moonr / 3, moony - moonr / 4, moonr / 4, COL(203, 213, 225));
            fb_fill_circle(moonx + moonr / 4, moony + moonr / 3, moonr / 5, COL(203, 213, 225));
        }
    }
    /* stars (seeded, steady) */
    {
        uint32_t s = 0x1234567u;
        for (int sk = 0; sk < th->stars; sk++) {
            s = s * 1664525u + 1013904223u;
            int sx = (int)((s >> 16) % (uint32_t)w);
            s = s * 1664525u + 1013904223u;
            int sy = (int)((s >> 16) % (uint32_t)(h * 3 / 5));
            fb_blend_rect(sx, sy, 2, 2, COL(226, 232, 240), 205);
            if ((sk & 7) == 0) {
                fb_blend_rect(sx - 1, sy + 1, 4, 1, COL(148, 163, 184), 120);
                fb_blend_rect(sx + 1, sy - 1, 1, 4, COL(148, 163, 184), 90);
            }
        }
    }
    int ridges[3] = { (int)(h * 0.80), (int)(h * 0.87), (int)(h * 0.93) };
    for (int ri = 0; ri < 3; ri++) {
        uint32_t rc = lerp_color(th->ridge, COL(0, 0, 0), ri * 22);
        int run_x = 0, run_top = -1;
        for (int x = 0; x <= w; x++) {
            int ytop = h;
            if (x < w) {
                int p1 = ((x >> 3) + ri * 57) & 63;
                int w1 = p1 < 32 ? p1 : 63 - p1;              /* 0..31, period 512px */
                int p2 = ((x >> 2) + ri * 29) & 31;
                int w2 = p2 < 16 ? p2 : 31 - p2;              /* 0..15, period 128px */
                int off = (w1 * 36 / 31) - 18 + (w2 * 12 / 15) - 6;
                ytop = ridges[ri] + off;
                if (ytop < 0) ytop = 0;
                if (ytop > h) ytop = h;
            }
            if (ytop != run_top) {
                if (run_top >= 0 && run_top < h)
                    fb_fill_rect(run_x, run_top, x - run_x, h - run_top, rc);
                run_x = x;
                run_top = ytop;
            }
        }
    }
    /* pine silhouettes standing on the front ridge line */
    {
        uint32_t pc = lerp_color(th->ridge, COL(0, 0, 0), 72);
        int base = (int)(h * 0.93);
        for (int px = 34; px < w - 24; px += 97) {
            int jx = px + ((px * 13) % 41) - 20;
            int p1 = ((jx >> 3) + 2 * 57) & 63;
            int w1 = p1 < 32 ? p1 : 63 - p1;
            int p2 = ((jx >> 2) + 2 * 29) & 31;
            int w2 = p2 < 16 ? p2 : 31 - p2;
            int off = (w1 * 36 / 31) - 18 + (w2 * 12 / 15) - 6;
            int gy = base + off;
            int th2 = 26 + ((jx * 7) % 15);   /* pine height 26..40 */
            fb_fill_rect(jx - 1, gy - 5, 3, 6, pc);
            for (int r2 = 0; r2 < th2; r2++) {
                int half = (r2 + 1) * 11 / th2;
                fb_fill_rect(jx - half, gy - 5 - th2 + r2, 2 * half + 1, 1, pc);
            }
        }
    }
    draw_text_shadow(w - 150, h - TASKBAR_H - 26, "SKY OS", COL(226, 232, 240), 1);
}

static void icon_rect(int i, int *x, int *y) {
    int per = 8; /* icons per column; extra apps flow into a second column */
    *x = 22 + (i / per) * 76;
    *y = 20 + (i % per) * 84;
}

static void clock_string(char *dst, int with_date);

/* Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm). */
static int days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void draw_desktop_widget(void) {
    char tb[16], db[16];
    clock_string(tb, 0);
    clock_string(db, 1);
    char date[11];
    for (int i = 0; i < 10; i++) date[i] = db[i];
    date[10] = '\0';
    int wx = g_fw - 300, wy = 26, ww = 274, wh = 118;
    if (wx < 200) return;
    draw_soft_shadow(wx, wy, ww, wh, 18);
    draw_glass_panel(wx, wy, ww, wh, 18, COL(2, 6, 23), 138);
    fb_fill_rounded(wx + 2, wy + 2, ww - 4, 2, 1, COL(125, 211, 252));
    draw_text_tracked(wx + 20, wy + 16, "SKY OS 1.0", COL(125, 211, 252), 1, 2);
    fb_draw_text(wx + 20, wy + 34, tb, COL(248, 250, 252), 3);
    fb_draw_text(wx + 20, wy + 66, date, COL(148, 163, 184), 1);
    {
        sky_time_t tt;
        rtc_now(&tt);
        int wd = ((days_from_civil(tt.year, tt.month, tt.day) % 7) + 7 + 4) % 7;
        static const char *WD[7] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
        fb_draw_text(wx + 20 + fb_text_width(date, 1) + 12, wy + 66, WD[wd], g_accent, 1);
    }
    uint32_t up = timer_uptime_s();
    char ub[8];
    fmt_u32(ub, up);
    char upstr[24] = "up ";
    for (int i = 0; ub[i]; i++) { upstr[3 + i] = ub[i]; upstr[4 + i] = '\0'; }
    kstrcat(upstr, "s");
    int ux = wx + ww - 20 - fb_text_width(upstr, 1);
    fb_draw_text(ux, wy + 66, upstr, COL(100, 116, 139), 1);
    draw_sparkle(wx + ww - 30, wy + 28, 9, COL(125, 211, 252));
}

/* System widget under the clock: live CPU sparkline + real free RAM. */
static void draw_desktop_syswidget(void) {
    int wx = g_fw - 300, wy = 26 + 118 + 10, ww = 274, wh = 104;
    if (wx < 200) return;
    draw_soft_shadow(wx, wy, ww, wh, 18);
    draw_glass_panel(wx, wy, ww, wh, 18, COL(2, 6, 23), 138);
    draw_text_tracked(wx + 20, wy + 14, "SYSTEM", COL(125, 211, 252), 1, 2);
    {
        char cb[12]; char nb[8];
        cb[0] = '\0';
        fmt_u32(nb, (unsigned)cpu_load);
        kstrcat(cb, nb);
        kstrcat(cb, "%");
        fb_draw_text(wx + ww - 20 - fb_text_width(cb, 1), wy + 14, cb, COL(248, 250, 252), 1);
    }
    int gx = wx + 20, gy = wy + 32, gw = ww - 40, gh = 36;
    fb_blend_rounded(gx, gy, gw, gh, 6, COL(2, 6, 23), 90);
    for (int g1 = 25; g1 <= 75; g1 += 25)
        fb_blend_rect(gx, gy + gh - gh * g1 / 100, gw, 1, COL(255, 255, 255), 26);
    if (cpu_hist_n > 1) {
        for (int i = 1; i < cpu_hist_n; i++) {
            int x0 = gx + (gw - 1) * (i - 1) / 89;
            int x1 = gx + (gw - 1) * i / 89;
            int y0 = gy + gh - 1 - cpu_hist[i - 1] * (gh - 2) / 100;
            int y1 = gy + gh - 1 - cpu_hist[i] * (gh - 2) / 100;
            draw_line(x0, y0, x1, y1, g_accent, 1);
        }
    }
    {
        extern char __bss_end;
        unsigned used = (unsigned)(uintptr_t)&__bss_end - 0x10000u;
        unsigned total = 0x9FC00u - 0x10000u;
        char rb[28]; char nb[12];
        kstrcpy(rb, "RAM free ");
        fmt_u32(nb, (total - used) / 1024u);
        kstrcat(rb, nb);
        kstrcat(rb, " KB");
        fb_draw_text(wx + 20, wy + wh - 22, rb, COL(148, 163, 184), 1);
    }
    draw_sparkle(wx + ww - 30, wy + wh - 17, 6, COL(125, 211, 252));
}

static void draw_desktop_icons(void) {
    for (int i = 0; i < APP_COUNT; i++) {
        int x, y;
        icon_rect(i, &x, &y);
        if (y + 80 > g_fh - TASKBAR_H) continue;
        if (i == hover_icon) fb_fill_rounded(x - 6, y - 6, 68, 68, 16, g_accent);
        draw_soft_shadow(x - 3, y - 3, 56, 56, 13);
        draw_app_icon_tile(x, y, 56, i);
        if (g_windows[i].used) {
            fb_fill_rounded(x + 22, y + 58, 12, 4, 2, COL(255, 255, 255));
        }
        int tw = fb_text_width(APPS[i].name, 1);
        int lx = x + 28 - tw / 2;
        fb_blend_rounded(lx - 8, y + 66, tw + 16, 16, 8, COL(2, 6, 23), 120);
        draw_text_shadow(lx, y + 70, APPS[i].name, COL(255, 255, 255), 1);
    }
}

static void draw_window(Window *w) {
    int focused = focused_type() == w->type;
    int x = w->x, y = w->y, ww = w->w, hh = w->h;
    draw_soft_shadow(x, y, ww, hh, 12);
    fb_fill_rounded(x - 1, y - 1, ww + 2, hh + 2, 13, focused ? lerp_color(g_accent, COL(255, 255, 255), 45) : COL(203, 213, 225));
    fb_fill_rounded(x, y, ww, hh, 12, COL(248, 250, 252));
    /* Mica-style titlebar: near-white gradient blending into the
     * content, dark titles — the accent lives in the buttons/icon. */
    uint32_t t_top = focused ? COL(252, 252, 253) : COL(237, 239, 243);
    uint32_t t_bot = focused ? COL(242, 244, 247) : COL(226, 229, 235);
    fb_fill_rounded_gradient(x, y, ww, TITLE_H, 12, t_top, t_bot);
    fb_blend_rect(x + 12, y + 1, ww - 24, 1, COL(255, 255, 255), 70);
    fb_fill_rect(x, y + TITLE_H - 12, ww, 12, t_bot);
    draw_app_icon_tile(x + 10, y + 8, 18, w->type);
    char title[40];
    int ti = 0;
    for (const char *sp = APPS[w->type].name; *sp && ti < 38; sp++) {
        char ch = *sp;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        title[ti++] = ch;
    }
    title[ti] = '\0';
    fb_draw_text(x + 36, y + 13, title, focused ? COL(15, 23, 42) : COL(100, 116, 139), 1);
    fb_fill_rect(x + 2, y + TITLE_H, ww - 4, 1, COL(203, 213, 225));

    struct { int off; uint32_t col; } btns[3] = {
        { 80, COL(245, 158, 11) }, { 54, COL(34, 197, 94) }, { 28, COL(244, 63, 94) }
    };
    for (int i = 0; i < 3; i++) {
        int bx = x + ww - btns[i].off;
        int by = y + 8;
        int bcx = bx + 9, bcy = by + 9;
        /* coloured traffic-light disc with a gloss highlight */
        fb_fill_circle(bcx, bcy, 8, btns[i].col);
        fb_blend_circle_soft(bcx - 3, bcy - 3, 5, COL(255, 255, 255), 80);
        if (i == 0) {        /* minimize: dash */
            fb_fill_rect(bcx - 4, bcy - 1, 9, 2, COL(255, 255, 255));
        } else if (i == 1) { /* maximize: square outline */
            fb_fill_rect(bcx - 4, bcy - 4, 9, 2, COL(255, 255, 255));
            fb_fill_rect(bcx - 4, bcy + 3, 9, 2, COL(255, 255, 255));
            fb_fill_rect(bcx - 4, bcy - 4, 2, 9, COL(255, 255, 255));
            fb_fill_rect(bcx + 3, bcy - 4, 2, 9, COL(255, 255, 255));
        } else {             /* close: X */
            draw_line(bcx - 3, bcy - 3, bcx + 3, bcy + 3, COL(255, 255, 255), 2);
            draw_line(bcx - 3, bcy + 3, bcx + 3, bcy - 3, COL(255, 255, 255), 2);
        }
    }

    int cx = x + 2, cy = y + TITLE_H, cw = ww - 4, chh = hh - TITLE_H - 2;
    if (cw > 0 && chh > 0) app_content_draw(w, cx, cy, cw, chh);
}

static void clock_string(char *dst, int with_date) {
    sky_time_t t;
    rtc_now(&t);
    dst[0] = '\0';
    char tmp[16];
    if (with_date) {
        fmt_u32(tmp, t.year); kstrcat(dst, tmp); kstrcat(dst, "-");
        fmt_pad2(tmp, t.month); kstrcat(dst, tmp); kstrcat(dst, "-");
        fmt_pad2(tmp, t.day); kstrcat(dst, tmp); kstrcat(dst, "  ");
    }
    fmt_pad2(tmp, t.hour); kstrcat(dst, tmp); kstrcat(dst, ":");
    fmt_pad2(tmp, t.minute); kstrcat(dst, tmp); kstrcat(dst, ":");
    fmt_pad2(tmp, t.second); kstrcat(dst, tmp);
}

static void draw_clock_region(void) {
    int w = 190;
    int x = g_fw - w;
    int y = g_fh - TASKBAR_H;
    fb_blend_rect(x + 6, y + 6, w - 12, TASKBAR_H - 12, COL(9, 13, 26), 205);
    fb_fill_rect(x + 6, y + 8, 1, TASKBAR_H - 16, COL(51, 65, 85));
    char tb[32];
    clock_string(tb, 0);
    int tw = fb_text_width(tb, 1);
    fb_draw_text(g_fw - 14 - tw, y + 8, tb, COL(226, 232, 240), 1);
    char db[32];
    clock_string(db, 1);
    char date[11];
    for (int i = 0; i < 10; i++) date[i] = db[i];
    date[10] = '\0';
    int dw = fb_text_width(date, 1);
    fb_draw_text(g_fw - 14 - dw, y + 24, date, COL(100, 116, 139), 1);
}

static void draw_taskbar(void) {
    int y = g_fh - TASKBAR_H;
    const Theme *th = &THEMES[theme_idx];
    if (g_glass) {
        /* acrylic: the wallpaper, blurred, under a dark tint */
        fb_blur_rect(0, y, g_fw, TASKBAR_H, 6);
        fb_blend_rect(0, y, g_fw, TASKBAR_H, COL(9, 13, 26), 172);
    } else {
        fb_fill_rect(0, y, g_fw, TASKBAR_H, COL(9, 13, 26));
        fb_blend_rect(0, y, g_fw, TASKBAR_H, th->bot, 70);
    }
    fb_fill_rounded_gradient(0, y, g_fw, 3, 1, lerp_color(g_accent, COL(255, 255, 255), 30), g_accent);
    fb_fill_rect(0, y + 3, g_fw, 1, lerp_color(g_accent, COL(0, 0, 0), 45));
    fb_fill_rounded_gradient(12, y + 8, 104, 28, 14,
                             lerp_color(g_accent, COL(255, 255, 255), 26),
                             lerp_color(g_accent, COL(0, 0, 0), 22));
    draw_sparkle(30, y + 22, 7, COL(255, 255, 255));
    fb_draw_text(44, y + 18, "Sky", COL(255, 255, 255), 1);
    int bx = 128;
    for (int zi = 0; zi < g_zcount; zi++) {
        int tt = g_zorder[zi];
        if (!g_windows[tt].used) continue;
        uint32_t base = APPS[tt].color;
        if (focused_type() == tt) {
            fb_fill_rounded_gradient(bx, y + 8, 132, 28, 9,
                                     lerp_color(base, COL(255, 255, 255), 28),
                                     lerp_color(base, COL(0, 0, 0), 24));
        } else {
            fb_blend_rounded(bx, y + 8, 132, 28, 9, COL(30, 41, 59), 170);
        }
        draw_app_icon_tile(bx + 7, y + 11, 22, tt);
        uint32_t tc = g_windows[tt].minimized ? COL(148, 163, 184) : COL(255, 255, 255);
        dtext(bx + 36, y + 18, APPS[tt].name, tc, 1, bx, 132);
        fb_fill_rounded(bx + 60, y + TASKBAR_H - 6, 12, 3, 1, COL(255, 255, 255));
        bx += 140;
        if (bx > g_fw - 200) break;
    }
    int trayx = g_fw - 196;
    fb_fill_circle(trayx, y + 15, 3, COL(34, 197, 94));
    fb_fill_circle(trayx, y + 27, 3, COL(56, 189, 248));
    draw_clock_region();
}

static char menu_query[24];
static int menu_query_len = 0;

/* case-insensitive substring match of the typed query against an app name */
static int app_matches_query(int i) {
    if (menu_query_len == 0) return 1;
    const char *n = APPS[i].name;
    for (int s = 0; n[s]; s++) {
        int ok = 1;
        for (int q = 0; q < menu_query_len; q++) {
            char a = n[s + q], b = menu_query[q];
            if (!a) { ok = 0; break; }
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

static void start_menu_rect(int *x, int *y, int *w, int *h) {
    *w = 288;
    *h = 56 + APP_COUNT * 36 + 44;   /* header + rows + footer */
    *x = 12;
    *y = g_fh - TASKBAR_H - *h - 8;
}

static void draw_start_menu(void) {
    if (!g_start_open) return;
    int x, y, w, h;
    start_menu_rect(&x, &y, &w, &h);
    draw_soft_shadow(x, y, w, h, 14);
    draw_glass_panel(x, y, w, h, 14, COL(2, 6, 23), 180);
    fb_fill_rounded_gradient(x, y, w, 3, 1, lerp_color(g_accent, COL(255, 255, 255), 30), g_accent);
    draw_sparkle(x + 34, y + 30, 12, g_accent);
    draw_sparkle(x + 34, y + 30, 6, COL(255, 255, 255));
    dtext(x + 54, y + 20, "Sky OS apps", COL(255, 255, 255), 1, x, w);
    if (menu_query_len == 0) {
        dtext(x + 54, y + 34, "Tap a tile or type to search", COL(148, 163, 184), 1, x, w);
    } else {
        char qline[32];
        qline[0] = '>';
        qline[1] = ' ';
        int qi = 2;
        for (int i = 0; menu_query[i] && qi < 30; i++) qline[qi++] = menu_query[i];
        qline[qi] = '\0';
        dtext(x + 54, y + 34, qline, g_accent, 1, x, w);
    }
    fb_fill_rect(x + 16, y + 50, w - 32, 1, COL(51, 65, 85));
    int iy = y + 56;
    int shown = 0;
    for (int i = 0; i < APP_COUNT; i++) {
        if (!app_matches_query(i)) continue;
        shown++;
        if (i == hover_menu_row)
            fb_blend_rounded(x + 8, iy, w - 16, 34, 9, COL(30, 41, 59), 170);
        if (i == focused_type() && g_windows[i].used)
            fb_blend_rounded(x + 8, iy, w - 16, 34, 9, COL(30, 58, 95), 200);
        draw_app_icon_tile(x + 14, iy + 4, 26, i);
        dtext(x + 50, iy + 5, APPS[i].name, COL(255, 255, 255), 1, x, w);
        dtext(x + 50, iy + 19, APPS[i].desc, COL(148, 163, 184), 1, x, w);
        iy += 36;
    }
    if (shown == 0)
        draw_text_centered(x + w / 2, y + 84, "No apps match", COL(100, 116, 139), 1);
    fb_fill_rect(x + 16, y + h - 28, w - 28, 1, COL(51, 65, 85));
    draw_sparkle(x + 24, y + h - 14, 5, g_accent);
    dtext(x + 36, y + h - 20, "Sky OS 1.0", COL(100, 116, 139), 1, x, w);
    /* power pills: reboot + shut down */
    fb_fill_rounded(x + w - 156, y + h - 24, 56, 18, 9, COL(30, 41, 59));
    fb_draw_text(x + w - 156 + 4, y + h - 19, "Reboot", COL(226, 232, 240), 1);
    fb_fill_rounded_gradient(x + w - 92, y + h - 24, 80, 18, 9, COL(251, 113, 133), COL(225, 29, 72));
    fb_draw_text(x + w - 92 + 4, y + h - 19, "Shut down", COL(255, 255, 255), 1);
}

/* ── cursor overlay (save/restore) ── */
static const char *const CURSOR_MAP[13] = {
    "X............",
    "XX...........",
    "X.X..........",
    "X..X.........",
    "X...X........",
    "X....X.......",
    "X.....X......",
    "X......X.....",
    "X.....XX.....",
    "X..X..X......",
    "X.X..XX......",
    "XX....X......",
    "X.....X......",
};
#define CURSOR_W 13
#define CURSOR_H 13
static uint32_t cursor_saved[CURSOR_H][CURSOR_W];
static int cursor_shown = 0;
static int cursor_dx = 0, cursor_dy = 0;

static void restore_cursor(void) {
    if (!cursor_shown) return;
    for (int r = 0; r < CURSOR_H; r++)
        for (int c = 0; c < CURSOR_W; c++)
            fb_putpixel(cursor_dx + c, cursor_dy + r, cursor_saved[r][c]);
    cursor_shown = 0;
}

static void save_and_draw_cursor(int mx, int my) {
    cursor_dx = mx;
    cursor_dy = my;
    for (int r = 0; r < CURSOR_H; r++)
        for (int c = 0; c < CURSOR_W; c++)
            cursor_saved[r][c] = fb_getpixel(mx + c, my + r);
    /* drop shadow outline (offset), accent fill, white outline on top */
    for (int r = 0; r < CURSOR_H; r++)
        for (int c = 0; c < CURSOR_W; c++)
            if (CURSOR_MAP[r][c] == 'X') fb_putpixel(mx + c + 1, my + r + 1, COL(15, 23, 42));
    for (int r = 0; r < CURSOR_H; r++) {
        int first = -1, last = -1;
        for (int c = 0; c < CURSOR_W; c++)
            if (CURSOR_MAP[r][c] == 'X') { if (first < 0) first = c; last = c; }
        if (first >= 0)
            for (int c = first; c <= last; c++) fb_putpixel(mx + c, my + r, g_accent);
    }
    for (int r = 0; r < CURSOR_H; r++)
        for (int c = 0; c < CURSOR_W; c++)
            if (CURSOR_MAP[r][c] == 'X') fb_putpixel(mx + c, my + r, COL(255, 255, 255));
    cursor_shown = 1;
}

/* ── Calendar popup (clock widget) ── */
static int days_in_month(int y, int m) {
    static const int DIM[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return DIM[m - 1];
}

static void draw_calendar(void) {
    sky_time_t tt;
    rtc_now(&tt);
    static const char *MONTHS[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    int wx = g_fw - 300, wy = 26 + 118 + 10, ww = 274, wh = 230;
    draw_soft_shadow(wx, wy, ww, wh, 16);
    draw_glass_panel(wx, wy, ww, wh, 16, COL(2, 6, 23), 175);
    char title[24];
    kstrcpy(title, MONTHS[tt.month - 1]);
    kstrcat(title, " ");
    char yb[8];
    fmt_u32(yb, (uint32_t)tt.year);
    kstrcat(title, yb);
    int tw = fb_text_width(title, 1);
    fb_draw_text(wx + (ww - tw) / 2, wy + 14, title, COL(248, 250, 252), 1);
    static const char *WDH[7] = {"S", "M", "T", "W", "T", "F", "S"};
    int pad = 16;
    int cellw = (ww - 2 * pad) / 7;
    int cellh = 28;
    int gy = wy + 40;
    for (int c = 0; c < 7; c++)
        fb_draw_text(wx + pad + c * cellw + (cellw - 8) / 2, gy, WDH[c], COL(100, 116, 139), 1);
    gy += 24;
    int wd0 = ((days_from_civil(tt.year, tt.month, 1) % 7) + 7 + 4) % 7;
    int dim = days_in_month(tt.year, tt.month);
    for (int d = 1; d <= dim; d++) {
        int idx = wd0 + d - 1;
        int cx = wx + pad + (idx % 7) * cellw;
        int cy2 = gy + (idx / 7) * cellh;
        char db[4];
        fmt_u32(db, (uint32_t)d);
        int btw = fb_text_width(db, 1);
        if (d == tt.day) {
            fb_fill_rounded(cx + 2, cy2 - 4, cellw - 4, 22, 8, g_accent);
            fb_draw_text(cx + (cellw - btw) / 2, cy2, db, COL(255, 255, 255), 1);
        } else {
            fb_draw_text(cx + (cellw - btw) / 2, cy2, db, COL(203, 213, 225), 1);
        }
    }
}

/* ── desktop context menu (right-click) ── */
static int ctx_open = 0, ctx_x = 0, ctx_y = 0;
#define CTX_W 224
#define CTX_ITEM_H 30
#define CTX_N 5
static const char *CTX_ITEMS[CTX_N] = {
    "Next wallpaper theme", "Terminal", "Calculator", "Minesweeper", "About Sky OS"
};

static void ctx_rect(int *x, int *y, int *w, int *h) {
    *w = CTX_W;
    *h = CTX_N * CTX_ITEM_H + 16;
    *x = ctx_x;
    *y = ctx_y;
    if (*x + *w > g_fw - 8) *x = g_fw - 8 - *w;
    if (*x < 8) *x = 8;
    if (*y + *h > g_fh - TASKBAR_H - 8) *y = g_fh - TASKBAR_H - 8 - *h;
    if (*y < 8) *y = 8;
}

static void ctx_action(int idx) {
    switch (idx) {
        case 0: theme_idx = (theme_idx + 1) % (int)(sizeof(THEMES) / sizeof(THEMES[0])); break;
        case 1: launch_app(APP_TERMINAL); break;
        case 2: launch_app(APP_CALC); break;
        case 3: launch_app(APP_MINES); break;
        default: launch_app(APP_ABOUT); break;
    }
    g_need_render = 1;
}

static void draw_context_menu(void) {
    int x, y, w, h;
    ctx_rect(&x, &y, &w, &h);
    draw_soft_shadow(x, y, w, h, 14);
    draw_glass_panel(x, y, w, h, 14, COL(2, 6, 23), 182);
    for (int i = 0; i < CTX_N; i++) {
        int iy = y + 8 + i * CTX_ITEM_H;
        fb_fill_rounded(x + 10, iy + 9, 10, 10, 3, g_accent);
        fb_draw_text(x + 30, iy + 7, CTX_ITEMS[i], COL(226, 232, 240), 1);
    }
}

/* titlebar right-click window menu */
static int wm_open = 0, wm_x = 0, wm_y = 0, wm_type = -1;
#define WM_W 204
#define WM_ITEM_H 30
#define WM_N 3
static void toggle_maximize(Window *w);
static void wm_rect(int *x, int *y, int *w, int *h) {
    *w = WM_W;
    *h = WM_N * WM_ITEM_H + 16;
    *x = wm_x;
    *y = wm_y;
    if (*x + *w > g_fw - 8) *x = g_fw - 8 - *w;
    if (*x < 8) *x = 8;
    if (*y + *h > g_fh - TASKBAR_H - 8) *y = g_fh - TASKBAR_H - 8 - *h;
    if (*y < 8) *y = 8;
}
static void wm_action(int idx) {
    if (wm_type < 0) return;
    Window *w = &g_windows[wm_type];
    if (!w->used) return;
    if (idx == 0) { w->minimized = 1; }
    else if (idx == 1) { toggle_maximize(w); }
    else if (idx == 2) { close_app(wm_type); }
    g_need_render = 1;
}
static void draw_win_menu(void) {
    int x, y, w, h;
    wm_rect(&x, &y, &w, &h);
    draw_soft_shadow(x, y, w, h, 14);
    draw_glass_panel(x, y, w, h, 14, COL(2, 6, 23), 182);
    const char *items[WM_N];
    Window *win = &g_windows[wm_type];
    items[0] = "Minimize";
    items[1] = (win && win->maximized) ? "Restore" : "Maximize";
    items[2] = "Close";
    for (int i = 0; i < WM_N; i++) {
        int iy = y + 8 + i * WM_ITEM_H;
        fb_fill_rounded(x + 10, iy + 9, 10, 10, 3, g_accent);
        fb_draw_text(x + 30, iy + 7, items[i], COL(226, 232, 240), 1);
    }
}

static void handle_mouse_right(int mx, int my); /* fwd: defined after handle_mouse_press */

static int drag_type = -1; /* declared here so the snap preview in render_scene can read it */

static void render_scene(void) {
    cursor_shown = 0; /* scene overwrites whatever was under the cursor */
    draw_wallpaper();
    draw_desktop_widget();
    draw_desktop_syswidget();
    if (cal_open) draw_calendar();
    draw_desktop_icons();
    /* snap preview: ghost of the target rect while dragging to an edge,
     * drawn under the windows so the dragged window stays crisp on top.
     * cursor_dx/dy hold the last drawn mouse position (one frame stale). */
    if (drag_type >= 0 && g_windows[drag_type].used && !g_windows[drag_type].maximized) {
        int H = g_fh - TASKBAR_H;
        int mx = cursor_dx, my = cursor_dy;
        int px = 0, py = 0, pw = 0, ph = 0;
        if (mx <= 10 && my <= 10) { pw = g_fw / 2; ph = H / 2; }
        else if (mx >= g_fw - 11 && my <= 10) { px = g_fw - g_fw / 2; pw = g_fw / 2; ph = H / 2; }
        else if (mx <= 10 && my >= H - 26) { py = H - H / 2; pw = g_fw / 2; ph = H / 2; }
        else if (mx >= g_fw - 11 && my >= H - 26) { px = g_fw - g_fw / 2; py = H - H / 2; pw = g_fw / 2; ph = H / 2; }
        else if (my <= 3) { pw = g_fw; ph = H; }
        else if (mx <= 10) { pw = g_fw / 2; ph = H; }
        else if (mx >= g_fw - 11) { px = g_fw - g_fw / 2; pw = g_fw / 2; ph = H; }
        if (pw > 0) {
            fb_blend_rounded(px + 8, py + 8, pw - 16, ph - 16, 12, g_accent, 42);
            fb_blend_rounded(px + 8, py + 8, pw - 16, ph - 16, 12, COL(255, 255, 255), 16);
        }
    }
    for (int i = 0; i < g_zcount; i++) {
        Window *w = &g_windows[g_zorder[i]];
        if (w->used && !w->minimized) draw_window(w);
    }
    /* open/close fade overlay for the animating window */
    if (win_anim_mode && win_anim_type >= 0 && g_windows[win_anim_type].used) {
        Window *aw = &g_windows[win_anim_type];
        uint32_t el = timer_uptime_ms() - win_anim_start;
        int alpha = 0;
        if (win_anim_mode == 1) { int rem = 260 - (int)el; alpha = rem <= 0 ? 0 : 170 * rem * rem / (260 * 260); }
        else alpha = el >= 180 ? 190 : 190 * (int)el * (int)el / (180 * 180);
        if (alpha > 0) fb_blend_rounded(aw->x, aw->y, aw->w, aw->h, 12, COL(2, 6, 23), alpha);
    }
    if (g_start_open) draw_start_menu();
    if (ctx_open) draw_context_menu();
    if (wm_open) draw_win_menu();
    draw_taskbar();
}

/* ── mouse handling ── */
/* drag_type is declared above render_scene */
static int drag_offx = 0, drag_offy = 0;
static int resize_type = -1, resize_mode = 0;   /* 1=right edge, 2=bottom edge, 3=corner */
static int resize_sx = 0, resize_sy = 0, resize_sw = 0, resize_sh = 0;
static int last_tb_type = -1;
static uint32_t last_tb_time = 0;

/* Snap a window to the left/right half of the screen (drag to edge). */
static void snap_window(Window *w, int side) {
    if (w->maximized) return;
    if (!w->snapped) {
        w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h;
    }
    int H = g_fh - TASKBAR_H;
    switch (side) {
        case 1: w->x = 0; w->y = 0; w->w = g_fw / 2; w->h = H; break;
        case 2: w->x = g_fw / 2; w->y = 0; w->w = g_fw - g_fw / 2; w->h = H; break;
        case 3: w->x = 0; w->y = 0; w->w = g_fw / 2; w->h = H / 2; break;
        case 4: w->x = g_fw / 2; w->y = 0; w->w = g_fw - g_fw / 2; w->h = H / 2; break;
        case 5: w->x = 0; w->y = H / 2; w->w = g_fw / 2; w->h = H - H / 2; break;
        default: w->x = g_fw / 2; w->y = H / 2; w->w = g_fw - g_fw / 2; w->h = H - H / 2; break;
    }
    w->snapped = side;
    g_need_render = 1;
}

/* Restore a snapped window under the cursor (titlebar drag-away). */
static void unsnap_window(Window *w, int mx) {
    if (!w->snapped) return;
    int rel = w->w > 0 ? (mx - w->x) * 100 / w->w : 50;
    w->x = w->sx; w->y = w->sy; w->w = w->sw; w->h = w->sh;
    w->snapped = 0;
    w->x = mx - rel * w->w / 100;
    if (w->x < 0) w->x = 0;
    if (w->x + w->w > g_fw) w->x = g_fw - w->w;
    if (w->x < 0) w->x = 0;
    g_need_render = 1;
}


static int point_in(int mx, int my, int x, int y, int w, int h) {
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

static void toggle_maximize(Window *w) {
    if (!w->maximized) {
        w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h;
        w->x = 0; w->y = 0;
        w->w = g_fw; w->h = g_fh - TASKBAR_H;
        w->maximized = 1;
        w->snapped = 0;
    } else {
        w->x = w->sx; w->y = w->sy; w->w = w->sw; w->h = w->sh;
        w->maximized = 0;
    }
    g_need_render = 1;
}

static void win_min_size(int t, int *mw, int *mh) {
    *mw = 280; *mh = 190;
    switch (t) {
        case APP_PAINT:   *mw = 620; *mh = 460; break;
        case APP_CALC:    *mw = 300; *mh = 430; break;
        case APP_MINES:   *mw = 300; *mh = 400; break;
        case APP_CLOCK:   *mw = 380; *mh = 380; break;
        case APP_STORE:   *mw = 500; *mh = 380; break;
        case APP_TERMINAL:*mw = 320; *mh = 220; break;
        case APP_FILES:   *mw = 470; *mh = 322; break;
        default: break;
    }
}

static void handle_mouse_press(int mx, int my) {
    int tb_y = g_fh - TASKBAR_H;

    /* start-menu items first */
    if (g_start_open) {
        int x, y, w, h;
        start_menu_rect(&x, &y, &w, &h);
        if (point_in(mx, my, x, y, w, h)) {
            int iy = y + 56;
            for (int i = 0; i < APP_COUNT; i++) {
                if (!app_matches_query(i)) continue;
                if (point_in(mx, my, x + 8, iy, w - 16, 34)) {
                    launch_app(i);
                    g_start_open = 0;
                    g_need_render = 1;
                    return;
                }
                iy += 36;
            }
            if (point_in(mx, my, x + w - 92, y + h - 24, 80, 18)) {
                char cmd[16];
                kstrcpy(cmd, "shutdown");
                shell_execute(cmd); /* powers off via the QEMU port; may not return */
                return;
            }
            if (point_in(mx, my, x + w - 156, y + h - 24, 56, 18)) {
                char cmd[16];
                kstrcpy(cmd, "reboot");
                shell_execute(cmd); /* keyboard-controller reset pulse; may not return */
                return;
            }
            return; /* clicked panel padding: ignore */
        }
    }

    if (wm_open) {
        int wx2, wy2, ww2, wh2;
        wm_rect(&wx2, &wy2, &ww2, &wh2);
        if (point_in(mx, my, wx2, wy2, ww2, wh2)) {
            int idx = (my - wy2 - 8) / 30;
            wm_open = 0;
            if (idx >= 0 && idx < WM_N) wm_action(idx);
            return;
        }
        wm_open = 0;
        g_need_render = 1;
    }

    if (ctx_open) {
        int cx2, cy2, cw2, ch2;
        ctx_rect(&cx2, &cy2, &cw2, &ch2);
        if (point_in(mx, my, cx2, cy2, cw2, ch2)) {
            int idx = (my - cy2 - 8) / 30;
            ctx_open = 0;
            if (idx >= 0 && idx < CTX_N) ctx_action(idx);
            return;
        }
        ctx_open = 0;
        g_need_render = 1;
    }

    /* taskbar */
    if (my >= tb_y) {
        if (point_in(mx, my, 12, tb_y + 8, 96, 28)) {
            g_start_open = !g_start_open;
            g_need_render = 1;
            return;
        }
        int bx = 120;
        for (int zi = 0; zi < g_zcount; zi++) {
            int t = g_zorder[zi];
            if (!g_windows[t].used) continue;
            if (point_in(mx, my, bx, tb_y + 8, 132, 28)) {
                if (focused_type() == t) {
                    g_windows[t].minimized = 1;
                } else {
                    g_windows[t].minimized = 0;
                    bring_to_front(t);
                }
                g_need_render = 1;
                return;
            }
            bx += 140;
            if (bx > g_fw - 200) break;
        }
        if (g_start_open) { g_start_open = 0; g_need_render = 1; }
        return;
    }
    if (g_start_open) { g_start_open = 0; g_need_render = 1; }

    /* windows, topmost first */
    for (int zi = g_zcount - 1; zi >= 0; zi--) {
        int t = g_zorder[zi];
        Window *w = &g_windows[t];
        if (!w->used || w->minimized) continue;
        if (!point_in(mx, my, w->x, w->y, w->w, w->h)) continue;

        if (focused_type() != t) { bring_to_front(t); g_need_render = 1; }

        int by = w->y + 8;
        if (point_in(mx, my, w->x + w->w - 28, by, 18, 18)) { close_app(t); return; }
        if (point_in(mx, my, w->x + w->w - 54, by, 18, 18)) { toggle_maximize(w); return; }
        if (point_in(mx, my, w->x + w->w - 80, by, 18, 18)) {
            w->minimized = 1;
            g_need_render = 1;
            return;
        }
        if (my < w->y + TITLE_H) {
            if (w->snapped) {
                /* grab a snapped window: restore it under the cursor */
                unsnap_window(w, mx);
                drag_type = t;
                drag_offx = mx - w->x;
                drag_offy = my - w->y;
                return;
            }
            {
                uint32_t now = timer_uptime_ms();
                if (last_tb_type == t && now - last_tb_time < 500) {
                    /* double-click titlebar: maximize / restore */
                    last_tb_type = -1;
                    toggle_maximize(w);
                    return;
                }
                last_tb_type = t;
                last_tb_time = now;
                if (!w->maximized) {
                    drag_type = t;
                    drag_offx = mx - w->x;
                    drag_offy = my - w->y;
                }
            }
            return;
        }
        if (!w->maximized && !w->snapped) {
            int rx = w->x + w->w, by = w->y + w->h;
            int on_r = mx >= rx - 7 && mx < rx + 2;
            int on_b = my >= by - 7 && my < by + 2;
            if (on_r || on_b) {
                resize_type = t;
                resize_mode = (on_r && on_b) ? 3 : (on_r ? 1 : 2);
                resize_sx = mx; resize_sy = my;
                resize_sw = w->w; resize_sh = w->h;
                return;
            }
        }
        app_content_click(t, mx, my);
        return;
    }

    /* clock widget toggles the calendar popup */
    if (point_in(mx, my, g_fw - 300, 26, 274, 118)) {
        cal_open = !cal_open;
        g_need_render = 1;
        return;
    }
    if (cal_open) { cal_open = 0; g_need_render = 1; }

    /* desktop icons */
    for (int i = 0; i < APP_COUNT; i++) {
        int x, y;
        icon_rect(i, &x, &y);
        if (point_in(mx, my, x, y, 76, 76)) {
            launch_app(i);
            return;
        }
    }
}

static void handle_mouse_right(int mx, int my) {
    if (g_start_open) { g_start_open = 0; g_need_render = 1; }
    if (wm_open) { wm_open = 0; g_need_render = 1; return; }
    if (ctx_open) { ctx_open = 0; g_need_render = 1; return; }
    for (int zi = g_zcount - 1; zi >= 0; zi--) {
        int t = g_zorder[zi];
        Window *w = &g_windows[t];
        if (!w->used || w->minimized) continue;
        if (!point_in(mx, my, w->x, w->y, w->w, w->h)) continue;
        if (focused_type() != t) { bring_to_front(t); g_need_render = 1; }
        if (my < w->y + TITLE_H && mx < w->x + w->w - 98) {
            wm_type = t; wm_x = mx; wm_y = my; wm_open = 1; g_need_render = 1;
            return;
        }
        if (t == APP_MINES) mines_flag_click(mx, my);
        if (t == APP_PAINT && !paint_drawing && !paint_shape_active) {
            int ox, oy;
            paint_canvas_origin(w, &ox, &oy);
            int px = mx - ox, py = my - oy;
            if (px >= 0 && px < PAINT_W && py >= 0 && py < PAINT_H) {
                uint8_t idx = paint_canvas[py * PAINT_W + px];
                paint_color = paint_index_color(idx);
                paint_selected = idx > 0 ? idx - 1 : -1;
                ui_beep(1200, 40);
                g_need_render = 1;
            }
        }
        return;
    }
    if (my >= g_fh - TASKBAR_H) return;
    ctx_x = mx;
    ctx_y = my;
    ctx_open = 1;
    g_need_render = 1;
}

/* ── keyboard dispatch ── */
static void dispatch_key(int c) {
    if (c == KEY_ESC) {
        if (g_start_open) { g_start_open = 0; g_need_render = 1; }
        if (cal_open) { cal_open = 0; g_need_render = 1; }
        if (ctx_open) { ctx_open = 0; g_need_render = 1; }
        if (wm_open) { wm_open = 0; g_need_render = 1; }
        if (files_name_active) { files_name_active = 0; g_need_render = 1; }
        if (files_filter_active) { files_filter_active = 0; g_need_render = 1; }
        if (notes_find_active) { notes_find_active = 0; g_need_render = 1; }
        return;
    }
    if ((c == KEY_CTRL_C || c == KEY_CTRL_V || c == KEY_CTRL_X) && !g_start_open) {
        int ft2 = focused_type();
        if (ft2 == APP_NOTES) { notes_clipboard_key(c); g_need_render = 1; }
        else if (ft2 == APP_TERMINAL) {
            if (c == KEY_CTRL_C) {
                if (term_sel_active()) term_copy_selection();
                else clipboard_copy(term_input, term_input_len);
            }
            else if (c == KEY_CTRL_X) {
                clipboard_copy(term_input, term_input_len);
                term_input_len = 0;
                term_input[0] = '\0';
            } else {
                for (int i = 0; i < clipboard_len; i++) {
                    char ch = clipboard_buf[i];
                    if (ch == '\r') continue;
                    if (ch == '\n') ch = ' ';
                    if (ch < 32) continue;
                    term_feed_char(ch, 0);
                }
            }
            g_need_render = 1;
        } else if (ft2 == APP_SKYAI) {
            if (c == KEY_CTRL_C) clipboard_copy(ai_input, ai_input_len);
            else if (c == KEY_CTRL_V) {
                for (int i = 0; i < clipboard_len; i++) {
                    char ch = clipboard_buf[i];
                    if (ch == '\r') continue;
                    if (ch == '\n') ch = ' ';
                    if (ch < 32) continue;
                    ai_feed_char(ch);
                }
            }
            g_need_render = 1;
        } else if (ft2 == APP_FILES && (files_name_active || files_filter_active) && c == KEY_CTRL_V) {
            for (int i = 0; i < clipboard_len; i++) {
                char ch = clipboard_buf[i];
                if (ch < 32 || ch >= 127) continue;
                if (files_filter_active && !files_name_active) {
                    if (files_filter_len < 31) {
                        files_filter[files_filter_len++] = ch;
                        files_filter[files_filter_len] = '\0';
                        files_sel = -1;
                    }
                } else files_name_push(ch);
            }
            g_need_render = 1;
        }
        return;
    }
    if (c == KEY_CTRL_F && !g_start_open && focused_type() == APP_NOTES) {
        notes_find_open();
        g_need_render = 1;
        return;
    }
    if (c == KEY_CTRL_Z && !g_start_open && focused_type() == APP_PAINT) {
        paint_undo();
        return;
    }
    if (c == KEY_CTRL_Y && !g_start_open && focused_type() == APP_PAINT) {
        paint_redo_fn();
        return;
    }
    if ((c == KEY_UP || c == KEY_DOWN || c == KEY_LEFT || c == KEY_RIGHT) && !g_start_open) {
        int ft = focused_type();
        if (ft == APP_TERMINAL && (c == KEY_UP || c == KEY_DOWN))
            term_history_recall(c == KEY_UP ? -1 : 1, 0);
        else if (ft == APP_NOTES) { notes_key(c); g_need_render = 1; }
        return;
    }
    if (c == KEY_ENTER) c = '\n';
    else if (c == KEY_BACKSPACE) c = '\b';
    else if (c <= 0) return;

    /* start-menu search captures the keyboard while open */
    if (g_start_open) {
        if (c == '\n') {
            for (int i = 0; i < APP_COUNT; i++) {
                if (app_matches_query(i)) {
                    launch_app(i);
                    g_start_open = 0;
                    menu_query_len = 0;
                    menu_query[0] = '\0';
                    g_need_render = 1;
                    break;
                }
            }
        } else if (c == '\b') {
            if (menu_query_len > 0) menu_query[--menu_query_len] = '\0';
            g_need_render = 1;
        } else if (c >= 32 && c < 127) {
            if (menu_query_len < 23) {
                menu_query[menu_query_len++] = (char)c;
                menu_query[menu_query_len] = '\0';
            }
            g_need_render = 1;
        }
        return;
    }

    int t = focused_type();
    if (t == APP_TERMINAL) term_feed_char(c, 0);
    else if (t == APP_SKYAI) ai_feed_char(c);
    else if (t == APP_CALC) { calc_key((char)c); g_need_render = 1; }
    else if (t == APP_NOTES) { if (notes_find_active) notes_find_key(c); else notes_key(c); g_need_render = 1; }
    else if (t == APP_CLOCK) { clock_key(c); g_need_render = 1; }
    else if (t == APP_FILES && (files_name_active || files_filter_active)) { files_input_key(c); g_need_render = 1; }
    /* other apps: keyboard reserved (paint/monitor/settings/about) */
}


/* Blink-friendly partial update: redraw ONLY the input cursor block
 * of the focused text app instead of the whole scene. The main loop
 * has already restored the mouse cursor overlay at this point. */
static void blink_cursor_partial(void) {
    int ft = focused_type();
    if (ft == APP_TERMINAL) {
        Window *w = &g_windows[APP_TERMINAL];
        int cx = w->x + 2, cy = w->y + TITLE_H, ch = w->h - TITLE_H - 2;
        int maxlines = (ch - 14) / 11;
        if (maxlines < 2) return;
        /* prompt row = right after the history lines term_draw actually drew */
        int show = maxlines - 1;
        int start = term_count - show;
        if (start < 0) start = 0;
        int y = cy + 10 + (term_count - start) * 11;
        int curx = cx + 12 + fb_text_width(PROMPT, 1) + term_input_len * 8;
        /* erase colour must match the gradient backdrop at this row */
        uint32_t bg = lerp_color(COL(8, 13, 26), COL(11, 19, 38), ch > 1 ? (y - cy) * 255 / (ch - 1) : 0);
        fb_fill_rect(curx + 1, y, 7, 9, g_blink ? COL(56, 189, 248) : bg);
    } else if (ft == APP_SKYAI && ai_input_len > 0) {
        Window *w = &g_windows[APP_SKYAI];
        int cx = w->x + 2, cy = w->y + TITLE_H, ch = w->h - TITLE_H - 2;
        int iy = cy + ch - 40 - 10;
        int curx = cx + 22 + ai_input_len * 8;
        fb_fill_rect(curx + 1, iy + 10, 7, 11, g_blink ? g_accent : COL(255, 255, 255));
    }
}

/* ── splash ── */
static void render_splash(int prog_per_mille) {
    const Theme *th = &THEMES[theme_idx];
    int w = g_fw, h = g_fh;
    uint32_t mid = lerp_color(th->top, th->glow, 35);
    for (int y = 0; y < h; y++) {
        int tt = y * 100 / (h > 1 ? h - 1 : 1);
        uint32_t c = tt < 55 ? lerp_color(th->top, mid, tt * 255 / 55)
                             : lerp_color(mid, th->bot, (tt - 55) * 255 / 45);
        fb_fill_rect(0, y, w, 1, c);
    }
    int cx = w / 2;
    int cy = h / 2;
    fb_blend_circle_soft(cx, cy - 120, 86, th->accent, 40);
    draw_sparkle(cx, cy - 120, 34, COL(255, 255, 255));
    draw_sparkle(cx, cy - 120, 20, th->accent);
    draw_sparkle(cx + 46, cy - 146, 9, COL(255, 255, 255));
    draw_sparkle(cx - 44, cy - 156, 6, COL(226, 232, 240));
    draw_diamond_outline(cx, cy - 120, 54, th->glow, 2);
    draw_text_centered_tracked(cx, cy - 64, "SKY OS", COL(226, 232, 240), 1, 3);
    draw_text_centered_shadow(cx, cy - 44, "Sky OS", COL(255, 255, 255), 4);
    draw_text_centered_shadow(cx, cy + 2, "The OS that listens.", COL(148, 163, 184), 1);
    int bw = 340;
    int bx = cx - bw / 2;
    int by = cy + 66;
    fb_blend_rounded(bx - 2, by - 2, bw + 4, 14, 7, COL(2, 6, 23), 120);
    fb_fill_rounded(bx, by, bw, 10, 5, COL(30, 41, 59));
    int fw2 = bw * clampi(prog_per_mille, 0, 1000) / 1000;
    if (fw2 > 0) {
        fb_fill_rounded_gradient(bx, by, fw2, 10, 5,
                                 lerp_color(g_accent, COL(255, 255, 255), 30), g_accent);
        draw_sparkle(bx + fw2, by + 5, 5, COL(255, 255, 255));
    }
    draw_text_centered(cx, by + 24, "native kernel - no web - voice & text AI", COL(100, 116, 139), 1);
}

/* ── main entry ── */
/* ── login greeter ── */
static void render_login(const char *pw, int pw_len) {
    (void)pw;
    draw_wallpaper();
    fb_blend_rect(0, 0, g_fw, g_fh, COL(2, 6, 23), 56);
    int cx = g_fw / 2, cy = g_fh / 2;
    fb_blend_circle_soft(cx, cy - 150, 72, g_accent, 46);
    draw_sparkle(cx, cy - 150, 30, COL(255, 255, 255));
    draw_sparkle(cx, cy - 150, 17, g_accent);
    char tb[16], db[16];
    clock_string(tb, 0);
    clock_string(db, 1);
    char dline[32];
    int di = 0;
    for (int i = 0; i < 10; i++) dline[di++] = db[i];
    dline[di++] = ' ';
    dline[di++] = ' ';
    sky_time_t tt;
    rtc_now(&tt);
    int wd = ((days_from_civil(tt.year, tt.month, tt.day) % 7) + 7 + 4) % 7;
    static const char *WD[7] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
    for (int i = 0; WD[wd][i]; i++) dline[di++] = WD[wd][i];
    dline[di] = '\0';
    draw_text_centered_shadow(cx, cy - 88, tb, COL(255, 255, 255), 4);
    draw_text_centered_tracked(cx, cy - 48, dline, COL(203, 213, 225), 1, 1);
    /* avatar + user name */
    fb_fill_circle(cx, cy + 2, 27, g_accent);
    draw_sparkle(cx, cy + 2, 14, COL(255, 255, 255));
    draw_text_centered_shadow(cx, cy + 38, "sky", COL(255, 255, 255), 2);
    /* password pill with dot feedback */
    int pw_w = 280, pw_x = cx - pw_w / 2, pw_y = cy + 76;
    fb_blend_rounded(pw_x, pw_y, pw_w, 34, 17, COL(2, 6, 23), 150);
    fb_fill_rounded(pw_x, pw_y, pw_w, 2, 1, g_accent);
    if (pw_len == 0) {
        draw_text_centered(cx, pw_y + 13, "Password (anything works)", COL(148, 163, 184), 1);
    } else {
        int dots = pw_len < 17 ? pw_len : 17;
        for (int i = 0; i < dots; i++)
            fb_fill_circle(pw_x + 26 + i * 14, pw_y + 17, 4, COL(255, 255, 255));
    }
    draw_text_centered(cx, pw_y + 46, "Press ENTER or click to sign in", COL(148, 163, 184), 1);
    fb_draw_text(18, g_fh - TASKBAR_H - 22, "Sky OS 1.0 Aurora", COL(148, 163, 184), 1);
    draw_sparkle(g_fw - 28, g_fh - TASKBAR_H - 18, 7, g_accent);
}

static void login_run(void) {
    char pw[33];
    int pw_len = 0;
    int prev_b = 0;
    pw[0] = '\0';
    cursor_shown = 0;
    render_login(pw, pw_len);
    uint32_t last_sec = timer_uptime_s();
    for (;;) {
        timer_poll();
        restore_cursor();
        mouse_poll();
        int mx, my, mb;
        mouse_get_state(&mx, &my, &mb);
        if ((mb & MOUSE_LEFT) && !(prev_b & MOUSE_LEFT)) break; /* click anywhere signs in */
        prev_b = mb;
        int done = 0;
        for (int guard = 0; guard < 16; guard++) {
            int kb = keyboard_getc();
            if (kb == 0) break;
            if (kb == KEY_ENTER || kb == '\n' || kb == '\r') { done = 1; break; }
            if (kb == KEY_BACKSPACE || kb == '\b') {
                if (pw_len > 0) pw[--pw_len] = '\0';
                render_login(pw, pw_len);
            } else if (kb >= 32 && kb < 127 && pw_len < 32) {
                pw[pw_len++] = (char)kb;
                pw[pw_len] = '\0';
                render_login(pw, pw_len);
            }
        }
        if (done) break;
        for (int guard = 0; guard < 64; guard++) {
            int sc = serial_getc();
            if (sc < 0) break;
            /* stop at the newline: anything queued behind it belongs
             * to the shell, not the password */
            if (sc == '\n' || sc == '\r') { done = 1; break; }
        }
        if (done) break;
        uint32_t sec = timer_uptime_s();
        if (sec != last_sec) { last_sec = sec; render_login(pw, pw_len); }
        save_and_draw_cursor(mx, my);
        __asm__ volatile ("pause");
    }
    restore_cursor();
    ui_beep(659, 90);
    ui_beep(988, 150);
}

void gui_run(void) {
    const framebuffer_t *fb = fb_info();
    g_fw = fb->width;
    g_fh = fb->height;
    theme_idx = 0;
    g_accent = THEMES[0].accent;

    mouse_init(g_fw, g_fh);

    /* splash (~1.4 s), draining input so nothing leaks into apps */
    uint32_t t0 = timer_uptime_ms();
    int last_prog = -1;
    for (;;) {
        timer_poll();
        mouse_poll();
        (void)keyboard_getc();
        (void)serial_getc();
        uint32_t el = timer_uptime_ms() - t0;
        int prog = (int)(el * 1000u / 1400u);
        if (prog >= 1000) break;
        if (last_prog < 0 || prog - last_prog >= 40) {
            render_splash(prog);
            last_prog = prog;
        }
        __asm__ volatile ("pause");
    }

    login_run();

    term_init();
    ai_init();
    launch_app(APP_TERMINAL);
    kprint(PROMPT); /* serial mirror: shell prompt ready for headless tests */
    g_need_render = 1;

    int prev_b = 0, prev_x = -1, prev_y = -1;
    uint32_t last_sec = 0xFFFFFFFFu;
    uint32_t last_blink = 0, last_sample = 0, last_render = 0;

    for (;;) {
        timer_poll();
        restore_cursor();

        /* mouse */
        mouse_poll();
        int mx, my, mb;
        mouse_get_state(&mx, &my, &mb);
        if ((mb & MOUSE_LEFT) && !(prev_b & MOUSE_LEFT)) {
            handle_mouse_press(mx, my);
            cpu_activity = 1;
        }
        if ((mb & MOUSE_RIGHT) && !(prev_b & MOUSE_RIGHT)) {
            handle_mouse_right(mx, my);
            cpu_activity = 1;
        }
        if (mb & MOUSE_LEFT) {
            if (resize_type >= 0) {
                Window *w = &g_windows[resize_type];
                int minw, minh;
                win_min_size(resize_type, &minw, &minh);
                if (resize_mode == 1 || resize_mode == 3) {
                    int nw = clampi(resize_sw + (mx - resize_sx), minw, g_fw - w->x);
                    if (nw != w->w) { w->w = nw; g_need_render = 1; }
                }
                if (resize_mode == 2 || resize_mode == 3) {
                    int nh = clampi(resize_sh + (my - resize_sy), minh, g_fh - TASKBAR_H - w->y);
                    if (nh != w->h) { w->h = nh; g_need_render = 1; }
                }
                cpu_activity = 1;
            } else if (drag_type >= 0) {
                Window *w = &g_windows[drag_type];
                if (!w->maximized) {
                    int nx = clampi(mx - drag_offx, 0, g_fw - 90);
                    int ny = clampi(my - drag_offy, 0, g_fh - TASKBAR_H - 24);
                    if (nx != w->x || ny != w->y) {
                        w->x = nx;
                        w->y = ny;
                        g_need_render = 1;
                    }
                }
            } else if (paint_drawing && g_windows[APP_PAINT].used) {
                paint_stroke_to(mx, my);
            } else if (notes_dragging && g_windows[APP_NOTES].used && focused_type() == APP_NOTES) {
                int np = notes_pos_from_xy(mx, my);
                if (np != notes_pos) { notes_pos = np; g_need_render = 1; }
            } else if (term_dragging && g_windows[APP_TERMINAL].used && focused_type() == APP_TERMINAL) {
                int tl, tc;
                term_pos_from_xy(mx, my, &tl, &tc);
                if (tl != term_sel_bl || tc != term_sel_bc) {
                    term_sel_bl = tl;
                    term_sel_bc = tc;
                    g_need_render = 1;
                }
            }
            cpu_activity = 1;
        } else {
            /* dropping a drag: corners snap to quarters, the top edge
             * maximizes, and the left/right edges snap to halves */
            if (drag_type >= 0 && !g_windows[drag_type].maximized) {
                Window *dw = &g_windows[drag_type];
                int H = g_fh - TASKBAR_H;
                if (mx <= 10 && my <= 10) snap_window(dw, 3);
                else if (mx >= g_fw - 11 && my <= 10) snap_window(dw, 4);
                else if (mx <= 10 && my >= H - 26) snap_window(dw, 5);
                else if (mx >= g_fw - 11 && my >= H - 26) snap_window(dw, 6);
                else if (my <= 3) { toggle_maximize(dw); g_need_render = 1; }
                else if (mx <= 8 || dw->x <= 0) snap_window(dw, 1);
                else if (mx >= g_fw - 9 || dw->x + dw->w >= g_fw) snap_window(dw, 2);
            }
            drag_type = -1;
            resize_type = -1;
            if (paint_shape_active) paint_shape_commit();
            paint_drawing = 0;
            paint_journal_end();
            notes_dragging = 0;
            term_dragging = 0;
            paint_last_valid = 0;
        }
        if (mx != prev_x || my != prev_y) cpu_activity = 1;
        prev_x = mx; prev_y = my; prev_b = mb;
        /* hover tracking: repaint only when the hovered target changes */
        {
            static int menu_was_open = 0;
            if (g_start_open && !menu_was_open) { menu_query_len = 0; menu_query[0] = '\0'; }
            menu_was_open = g_start_open;
            int nh_icon = -1, nh_row = -1;
            if (g_start_open) {
                int smx, smy, smw, smh;
                start_menu_rect(&smx, &smy, &smw, &smh);
                int packed = 0;
                for (int i = 0; i < APP_COUNT; i++) {
                    if (!app_matches_query(i)) continue;
                    if (point_in(mx, my, smx + 8, smy + 56 + packed * 36, smw - 16, 34)) nh_row = i;
                    packed++;
                }
            } else {
                for (int i = 0; i < APP_COUNT; i++) {
                    int hx, hy;
                    icon_rect(i, &hx, &hy);
                    if (point_in(mx, my, hx, hy, 76, 76)) { nh_icon = i; break; }
                }
            }
            if (nh_icon != hover_icon || nh_row != hover_menu_row) {
                hover_icon = nh_icon;
                hover_menu_row = nh_row;
                g_need_render = 1;
            }
        }

        /* keyboard */
        for (int guard = 0; guard < 16; guard++) {
            int kb = keyboard_getc();
            if (kb == 0) break;
            dispatch_key(kb);
            cpu_activity = 1;
        }

        /* serial -> Terminal app (headless tests, online console) */
        for (int guard = 0; guard < 128; guard++) {
            int sc = serial_getc();
            if (sc < 0) break;
            term_ensure_open();
            term_feed_char(sc, 1);
            cpu_activity = 1;
        }

        /* one-second tick: clock region only (cheap partial redraw) */
        uint32_t sec = timer_uptime_s();
        if (sec != last_sec) {
            last_sec = sec;
            draw_clock_region();
        }

        /* cursor blink + monitor sampling at 2 Hz */
        uint32_t now = timer_uptime_ms();
        if (now - last_blink >= 530) {
            last_blink = now;
            g_blink = !g_blink;
            blink_cursor_partial();
        }
        if (now - last_sample >= 1000) {
            last_sample = now;
            if (g_windows[APP_MONITOR].used && !g_windows[APP_MONITOR].minimized) {
                monitor_sample();
                g_need_render = 1;
            }
        }

        /* window fade animation tick */
        if (win_anim_mode) {
            uint32_t el = now - win_anim_start;
            uint32_t dur = win_anim_mode == 1 ? 260u : 180u;
            if (el >= dur) anim_finish();
            g_need_render = 1;
        }
        clk_tick();
        if (clock_is_running() && g_windows[APP_CLOCK].used && !g_windows[APP_CLOCK].minimized) g_need_render = 1;

        /* coalesce render requests: at most one full scene per 150ms of
         * guest time (30ms while a window animation runs), so a burst
         * of keystrokes batches into one repaint */
        if (g_need_render && now - last_render >= (win_anim_mode ? 30u : 150u)) {
            last_render = now;
            render_scene();
            g_need_render = 0;
        }
        save_and_draw_cursor(mx, my);
        __asm__ volatile ("pause");
    }
}
