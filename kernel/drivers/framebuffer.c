/* Sky Kernel — linear framebuffer (Bochs VBE DISPI) + drawing.
 *
 * QEMU's std VGA (and Bochs) expose a tiny register file at I/O
 * ports 0x1CE (index) / 0x1CF (data): write a resolution + bpp,
 * set ENABLE|LFB_ENABLE, and the card maps a linear aperture
 * (the VGA device's PCI BAR0 — read back here, never assumed).
 * On hardware without VBE (e.g. a bare CPU emulator) every read
 * returns 0 and init fails cleanly so kernel_main can fall back
 * to the text shell.
 *
 * Pixels are 32-bit 0x00RRGGBB (memory order B,G,R,x — the usual
 * BGRX layout). All drawing clips against the visible area. */

#include "framebuffer.h"
#include "io.h"
#include "pci.h"
#include "kstring.h"

#define VBE_INDEX_PORT 0x01CE
#define VBE_DATA_PORT  0x01CF

#define VBE_ID        0x0
#define VBE_XRES      0x1
#define VBE_YRES      0x2
#define VBE_BPP       0x3
#define VBE_ENABLE    0x4
#define VBE_BANK      0x5
#define VBE_VIRT_W    0x6
#define VBE_VIRT_H    0x7
#define VBE_X_OFF     0x8
#define VBE_Y_OFF     0x9

#define VBE_ENABLED   0x0001
#define VBE_LFB       0x0040
#define VBE_NOCLEARMEM 0x8000

#define FB_W 1024
#define FB_H 768
#define FB_BPP 32

extern const uint8_t *font_aa_glyph(char c);

static framebuffer_t g_fb;

static uint16_t vbe_read(uint16_t idx) {
    outw(VBE_INDEX_PORT, idx);
    return inw(VBE_DATA_PORT);
}

static void vbe_write(uint16_t idx, uint16_t val) {
    outw(VBE_INDEX_PORT, idx);
    outw(VBE_DATA_PORT, val);
}

/* Find the display controller (class 0x03) and return its BAR0
 * memory base — where QEMU maps the linear framebuffer. */
static uint32_t find_vga_lfb_base(void) {
    for (uint8_t slot = 0; slot < 32; slot++) {
        uint32_t id = pci_config_read32(0, slot, 0, 0x00);
        uint16_t vendor = (uint16_t)(id & 0xFFFFu);
        if (vendor == 0xFFFFu || vendor == 0x0000u) continue;
        uint32_t class_rev = pci_config_read32(0, slot, 0, 0x08);
        if ((class_rev >> 24) != 0x03u) continue; /* not a display device */
        uint32_t bar0 = pci_config_read32(0, slot, 0, 0x10);
        if ((bar0 & 0x1u) == 0) {                  /* memory BAR (not I/O) */
            uint32_t base = bar0 & 0xFFFFFFF0u;
            if (base != 0) return base;
        }
    }
    return 0;
}

int framebuffer_init(void) {
    kmemset(&g_fb, 0, sizeof(g_fb));

    uint16_t id = vbe_read(VBE_ID);
    if (id == 0x0000u || id == 0xFFFFu) return 0;  /* no VBE hardware */

    vbe_write(VBE_ID, 0xB0C5);                     /* Bochs VBE id */
    vbe_write(VBE_XRES, FB_W);
    vbe_write(VBE_YRES, FB_H);
    vbe_write(VBE_BPP, FB_BPP);
    vbe_write(VBE_VIRT_W, FB_W);
    vbe_write(VBE_VIRT_H, FB_H);
    vbe_write(VBE_X_OFF, 0);
    vbe_write(VBE_Y_OFF, 0);
    vbe_write(VBE_ENABLE, VBE_ENABLED | VBE_LFB | VBE_NOCLEARMEM);

    /* Verify the mode actually stuck before trusting it. */
    if (vbe_read(VBE_XRES) != FB_W || vbe_read(VBE_YRES) != FB_H ||
        vbe_read(VBE_BPP) != FB_BPP || !(vbe_read(VBE_ENABLE) & VBE_ENABLED)) {
        return 0;
    }

    uint16_t virt_w = vbe_read(VBE_VIRT_W);
    if (virt_w < FB_W) virt_w = FB_W;

    uint32_t base = find_vga_lfb_base();
    if (base == 0) base = 0xE0000000u;             /* QEMU std-VGA default aperture */

    g_fb.pixels = (volatile uint32_t *)(uintptr_t)base;
    g_fb.width = FB_W;
    g_fb.height = FB_H;
    g_fb.pitch_pixels = virt_w;
    g_fb.bpp = FB_BPP;
    g_fb.base = base;
    g_fb.available = 1;

    return 1;
}

const framebuffer_t *fb_info(void) { return &g_fb; }

void fb_putpixel(int x, int y, uint32_t color) {
    if (!g_fb.available) return;
    if (x < 0 || y < 0 || x >= g_fb.width || y >= g_fb.height) return;
    g_fb.pixels[y * g_fb.pitch_pixels + x] = color;
}

uint32_t fb_getpixel(int x, int y) {
    if (!g_fb.available || x < 0 || y < 0 || x >= g_fb.width || y >= g_fb.height) return 0;
    return g_fb.pixels[y * g_fb.pitch_pixels + x];
}

void fb_fill_rect(int x, int y, int w, int h, uint32_t color) {
    if (!g_fb.available || w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > g_fb.width ? g_fb.width : x + w;
    int y1 = y + h > g_fb.height ? g_fb.height : y + h;
    if (x1 <= x0 || y1 <= y0) return;
    for (int yy = y0; yy < y1; yy++) {
        volatile uint32_t *row = &g_fb.pixels[yy * g_fb.pitch_pixels + x0];
        for (int xx = x0; xx < x1; xx++) row[xx - x0] = color;
    }
}

/* Inset of a rounded corner on row d (0 = top row): the corner is a
 * quarter circle of radius r centred at (r, r) from the corner. */
static int corner_inset(int d, int r) {
    int t = r - d;                    /* vertical distance from centre */
    int ext = 0;
    for (int e = 0; e <= r; e++) {
        if (e * e + t * t <= r * r) ext = e;
    }
    int inset = r - ext;
    return inset < 0 ? 0 : inset;
}

void fb_fill_rounded(int x, int y, int w, int h, int r, uint32_t color) {
    if (!g_fb.available || w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r < 0) r = 0;
    for (int row = 0; row < h; row++) {
        int inset = 0;
        if (row < r) inset = corner_inset(row, r);
        else if (row >= h - r) inset = corner_inset(h - 1 - row, r);
        fb_fill_rect(x + inset, y + row, w - 2 * inset, 1, color);
    }
}

/* Rounded divide-by-255 via multiply-free trick (v <= 255*255). */
static int fb_div255(int v) {
    int t = v + 128;
    return (t + (t >> 8)) >> 8;
}

static uint32_t blend_px(uint32_t fg, uint32_t bg, int alpha) {
    int a = alpha;
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    int r = fb_div255((int)(((fg >> 16) & 0xFFu) * (uint32_t)a + (((bg >> 16) & 0xFFu) * (uint32_t)(255 - a))));
    int g = fb_div255((int)(((fg >> 8) & 0xFFu) * (uint32_t)a + (((bg >> 8) & 0xFFu) * (uint32_t)(255 - a))));
    int b = fb_div255((int)(((fg & 0xFFu) * (uint32_t)a) + (((bg & 0xFFu) * (uint32_t)(255 - a)))));
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

void fb_blend_rect(int x, int y, int w, int h, uint32_t color, int alpha) {
    if (!g_fb.available || w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > g_fb.width ? g_fb.width : x + w;
    int y1 = y + h > g_fb.height ? g_fb.height : y + h;
    for (int yy = y0; yy < y1; yy++) {
        for (int xx = x0; xx < x1; xx++) {
            uint32_t bg = g_fb.pixels[yy * g_fb.pitch_pixels + xx];
            g_fb.pixels[yy * g_fb.pitch_pixels + xx] = blend_px(color, bg, alpha);
        }
    }
}


static uint32_t fb_lerp_rgb(uint32_t a, uint32_t b, int t) { /* t: 0..255 */
    uint32_t ca[3] = {(a >> 16) & 0xFFu, (a >> 8) & 0xFFu, a & 0xFFu};
    uint32_t cb[3] = {(b >> 16) & 0xFFu, (b >> 8) & 0xFFu, b & 0xFFu};
    uint32_t o[3];
    for (int i = 0; i < 3; i++) o[i] = (uint32_t)fb_div255((int)(ca[i] * (uint32_t)(255 - t) + cb[i] * (uint32_t)t));
    return (o[0] << 16) | (o[1] << 8) | o[2];
}

static int fb_isqrt(int v) {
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

void fb_fill_rounded_gradient(int x, int y, int w, int h, int r, uint32_t top, uint32_t bottom) {
    if (!g_fb.available || w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r < 0) r = 0;
    for (int row = 0; row < h; row++) {
        int inset = 0;
        if (row < r) inset = corner_inset(row, r);
        else if (row >= h - r) inset = corner_inset(h - 1 - row, r);
        int tt = h > 1 ? row * 255 / (h - 1) : 0;
        fb_fill_rect(x + inset, y + row, w - 2 * inset, 1, fb_lerp_rgb(top, bottom, tt));
    }
}

void fb_blend_rounded(int x, int y, int w, int h, int r, uint32_t color, int alpha) {
    if (!g_fb.available || w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r < 0) r = 0;
    for (int row = 0; row < h; row++) {
        int inset = 0;
        if (row < r) inset = corner_inset(row, r);
        else if (row >= h - r) inset = corner_inset(h - 1 - row, r);
        fb_blend_rect(x + inset, y + row, w - 2 * inset, 1, color, alpha);
    }
}

void fb_fill_circle(int cx, int cy, int r, uint32_t color) {
    if (!g_fb.available || r < 0) return;
    for (int dy = -r; dy <= r; dy++) {
        int half = fb_isqrt(r * r - dy * dy);
        fb_fill_rect(cx - half, cy + dy, 2 * half + 1, 1, color);
    }
}

void fb_blend_circle_soft(int cx, int cy, int r, uint32_t color, int max_alpha) {
    if (!g_fb.available || r <= 0 || max_alpha <= 0) return;
    int step = r / 16 + 1;
    for (int dy = -r; dy <= r; dy++) {
        int half = fb_isqrt(r * r - dy * dy);
        for (int sx = -half; sx < half; sx += step) {
            int ex = sx + step > half ? half : sx + step;
            int dxm = (sx + ex) / 2;
            int d = fb_isqrt(dxm * dxm + dy * dy);
            if (d > r) d = r;
            int a = max_alpha * (r - d) / r;
            if (a > 0) fb_blend_rect(cx + sx, cy + dy, ex - sx, 1, color, a);
        }
    }
}

/* Line buffers for the sliding-window blur (screen-sized by design:
 * the framebuffer is a fixed 1024x768, and these live in BSS). */
static uint32_t blur_line[1024];
static uint32_t blur_col[768];

/* Separable box blur (horizontal then vertical sliding-window passes)
 * of a screen rect, in place. Gives panels a true frosted-glass
 * backdrop: the caller blurs first, then blends its tint over. */
void fb_blur_rect(int x, int y, int w, int h, int radius) {
    if (!g_fb.available || w <= 0 || h <= 0 || radius <= 0) return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > g_fb.width ? g_fb.width : x + w;
    int y1 = y + h > g_fb.height ? g_fb.height : y + h;
    int rw = x1 - x0, rh = y1 - y0;
    if (rw <= 0 || rh <= 0 || rw > 1024 || rh > 768) return;

    for (int yy = y0; yy < y1; yy++) {
        volatile uint32_t *row = &g_fb.pixels[yy * g_fb.pitch_pixels + x0];
        for (int i = 0; i < rw; i++) blur_line[i] = row[i];
        int sr = 0, sg = 0, sb = 0;
        int hi0 = radius < rw - 1 ? radius : rw - 1;
        for (int i = 0; i <= hi0; i++) {
            uint32_t p = blur_line[i];
            sr += (int)((p >> 16) & 0xFFu); sg += (int)((p >> 8) & 0xFFu); sb += (int)(p & 0xFFu);
        }
        int last_cnt = -1, inv = 0;
        for (int i = 0; i < rw; i++) {
            if (i > 0) {
                int add = i + radius;
                if (add < rw) {
                    uint32_t p = blur_line[add];
                    sr += (int)((p >> 16) & 0xFFu); sg += (int)((p >> 8) & 0xFFu); sb += (int)(p & 0xFFu);
                }
                int sub = i - radius - 1;
                if (sub >= 0) {
                    uint32_t p = blur_line[sub];
                    sr -= (int)((p >> 16) & 0xFFu); sg -= (int)((p >> 8) & 0xFFu); sb -= (int)(p & 0xFFu);
                }
            }
            int lo = i - radius > 0 ? i - radius : 0;
            int hi = i + radius < rw - 1 ? i + radius : rw - 1;
            int cnt = hi - lo + 1;
            if (cnt != last_cnt) { inv = (65536 + cnt / 2) / cnt; last_cnt = cnt; }
            row[i] = ((uint32_t)((sr * inv) >> 16) << 16) |
                     ((uint32_t)((sg * inv) >> 16) << 8) |
                     (uint32_t)((sb * inv) >> 16);
        }
    }

    for (int xx = x0; xx < x1; xx++) {
        for (int j = 0; j < rh; j++) blur_col[j] = g_fb.pixels[(y0 + j) * g_fb.pitch_pixels + xx];
        int sr = 0, sg = 0, sb = 0;
        int hi0 = radius < rh - 1 ? radius : rh - 1;
        for (int j = 0; j <= hi0; j++) {
            uint32_t p = blur_col[j];
            sr += (int)((p >> 16) & 0xFFu); sg += (int)((p >> 8) & 0xFFu); sb += (int)(p & 0xFFu);
        }
        int last_cnt = -1, inv = 0;
        for (int j = 0; j < rh; j++) {
            if (j > 0) {
                int add = j + radius;
                if (add < rh) {
                    uint32_t p = blur_col[add];
                    sr += (int)((p >> 16) & 0xFFu); sg += (int)((p >> 8) & 0xFFu); sb += (int)(p & 0xFFu);
                }
                int sub = j - radius - 1;
                if (sub >= 0) {
                    uint32_t p = blur_col[sub];
                    sr -= (int)((p >> 16) & 0xFFu); sg -= (int)((p >> 8) & 0xFFu); sb -= (int)(p & 0xFFu);
                }
            }
            int lo = j - radius > 0 ? j - radius : 0;
            int hi = j + radius < rh - 1 ? j + radius : rh - 1;
            int cnt = hi - lo + 1;
            if (cnt != last_cnt) { inv = (65536 + cnt / 2) / cnt; last_cnt = cnt; }
            g_fb.pixels[(y0 + j) * g_fb.pitch_pixels + xx] =
                ((uint32_t)((sr * inv) >> 16) << 16) |
                ((uint32_t)((sg * inv) >> 16) << 8) |
                (uint32_t)((sb * inv) >> 16);
        }
    }
}

/* Coverage (0..15) -> alpha, gamma-lifted so thin strokes survive:
 * a stronger lift at scale 1 (2x2 box-filtered, strokes are subpixel). */
static const uint8_t aa_gamma_lo[16] = {
    0, 58, 84, 105, 123, 139, 154, 168, 180, 193, 204, 215, 226, 236, 245, 255
};
static const uint8_t aa_gamma_hi[16] = {
    0, 29, 51, 70, 89, 106, 122, 139, 154, 169, 184, 199, 213, 227, 241, 255
};

static int aa_nibble(const uint8_t *g, int x, int y) {
    uint8_t b = g[(y * 16 + x) >> 1];
    return (x & 1) ? (int)(b & 0x0Fu) : (int)(b >> 4);
}

static void aa_plot(int px, int py, uint32_t color, int alpha) {
    if (alpha <= 0) return;
    if (px < 0 || py < 0 || px >= g_fb.width || py >= g_fb.height) return;
    volatile uint32_t *cell = &g_fb.pixels[py * g_fb.pitch_pixels + px];
    *cell = (alpha >= 255) ? color : blend_px(color, *cell, alpha);
}

void fb_draw_char(int x, int y, char c, uint32_t color, int scale) {
    if (!g_fb.available) return;
    if (scale < 1) scale = 1;
    if (scale > 8) scale = 8;
    const uint8_t *g = font_aa_glyph(c);
    int W = 8 * scale, H = 8 * scale;

    if (scale == 1) {
        /* 2x2 box filter of the 16x16 coverage grid into the 8x8 cell */
        for (int dy = 0; dy < 8; dy++) {
            for (int dx = 0; dx < 8; dx++) {
                int s = aa_nibble(g, 2 * dx, 2 * dy) + aa_nibble(g, 2 * dx + 1, 2 * dy) +
                        aa_nibble(g, 2 * dx, 2 * dy + 1) + aa_nibble(g, 2 * dx + 1, 2 * dy + 1);
                int idx = (s + 2) / 4;
                if (idx) aa_plot(x + dx, y + dy, color, aa_gamma_lo[idx]);
            }
        }
        return;
    }

    /* bilinear upsample of the coverage grid (exact at scale 2) */
    int sx0s[64], fxs[64], sy0s[64], fys[64];
    for (int dx = 0; dx < W; dx++) {
        int s = ((2 * dx + 1) * 2048) / W - 128;
        if (s < 0) s = 0;
        if (s > 15 * 256) s = 15 * 256;
        sx0s[dx] = s >> 8;
        fxs[dx] = s & 255;
    }
    for (int dy = 0; dy < H; dy++) {
        int s = ((2 * dy + 1) * 2048) / H - 128;
        if (s < 0) s = 0;
        if (s > 15 * 256) s = 15 * 256;
        sy0s[dy] = s >> 8;
        fys[dy] = s & 255;
    }
    for (int dy = 0; dy < H; dy++) {
        int y0 = sy0s[dy], y1 = y0 < 15 ? y0 + 1 : y0, fy = fys[dy];
        for (int dx = 0; dx < W; dx++) {
            int x0 = sx0s[dx], x1 = x0 < 15 ? x0 + 1 : x0, fx = fxs[dx];
            int top = aa_nibble(g, x0, y0) * (256 - fx) + aa_nibble(g, x1, y0) * fx;
            int bot = aa_nibble(g, x0, y1) * (256 - fx) + aa_nibble(g, x1, y1) * fx;
            int idx = ((top * (256 - fy) + bot * fy) / 256 + 128) / 256;
            if (idx) aa_plot(x + dx, y + dy, color, aa_gamma_hi[idx & 15]);
        }
    }
}

void fb_draw_text(int x, int y, const char *s, uint32_t color, int scale) {
    if (scale < 1) scale = 1;
    int cx = x;
    for (; *s; s++) {
        if (*s == '\t') { cx += 8 * scale * 4; continue; }
        fb_draw_char(cx, y, *s, color, scale);
        cx += 8 * scale;
    }
}

int fb_text_width(const char *s, int scale) {
    if (scale < 1) scale = 1;
    int n = 0;
    for (; *s; s++) n += (*s == '\t') ? 4 : 1;
    return n * 8 * scale;
}
