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

extern void font8x8_init(void);
extern const unsigned char *font8x8_glyph(char c);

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

    font8x8_init();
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

static uint32_t blend_px(uint32_t fg, uint32_t bg, int alpha) {
    int a = alpha;
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    uint32_t r = ((((fg >> 16) & 0xFFu) * (uint32_t)a + (((bg >> 16) & 0xFFu) * (uint32_t)(255 - a))) / 255u);
    uint32_t g = ((((fg >> 8) & 0xFFu) * (uint32_t)a + (((bg >> 8) & 0xFFu) * (uint32_t)(255 - a))) / 255u);
    uint32_t b = (((fg & 0xFFu) * (uint32_t)a + ((bg & 0xFFu) * (uint32_t)(255 - a))) / 255u);
    return (r << 16) | (g << 8) | b;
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
    for (int i = 0; i < 3; i++) o[i] = (ca[i] * (uint32_t)(255 - t) + cb[i] * (uint32_t)t) / 255u;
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

void fb_draw_char(int x, int y, char c, uint32_t color, int scale) {
    if (!g_fb.available) return;
    if (scale < 1) scale = 1;
    const unsigned char *glyph = font8x8_glyph(c);
    for (int row = 0; row < 8; row++) {
        unsigned char bits = glyph[row];
        if (!bits) continue;
        for (int col = 0; col < 8; col++) {
            if (bits & (0x80u >> col)) {
                fb_fill_rect(x + col * scale, y + row * scale, scale, scale, color);
            }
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
