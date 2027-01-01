/* Sky Kernel — linear framebuffer driver (Bochs VBE, QEMU std VGA).
 *
 * Switches the display from VGA text mode to a 1024x768x32 linear
 * framebuffer through the Bochs VBE DISPI ports (0x1CE/0x1CF) — the
 * same interface QEMU's `-vga std` exposes — and locates the
 * framebuffer aperture from the VGA device's PCI BAR0. Drawing
 * primitives + text rendering for the graphical desktop live here;
 * the window manager lives in kernel/subsystems/gui/. */
#ifndef SKY_FRAMEBUFFER_H
#define SKY_FRAMEBUFFER_H

#include <stdint.h>

typedef struct {
    volatile uint32_t *pixels; /* linear framebuffer (0x00RRGGBB) */
    int width;                 /* visible pixels per row          */
    int height;                /* visible rows                    */
    int pitch_pixels;          /* framebuffer row stride, pixels  */
    int bpp;
    uint32_t base;             /* physical framebuffer address    */
    int available;
} framebuffer_t;

/* Detect + program the VBE mode. Returns 1 on success (desktop can
 * run), 0 when no VBE display exists (text-shell fallback, e.g. a
 * CPU emulator without VGA hardware). */
int framebuffer_init(void);
const framebuffer_t *fb_info(void);

void fb_putpixel(int x, int y, uint32_t color);
uint32_t fb_getpixel(int x, int y);
void fb_fill_rect(int x, int y, int w, int h, uint32_t color);
void fb_fill_rounded(int x, int y, int w, int h, int r, uint32_t color);
/* Vertical two-stop gradient inside a rounded rect. */
void fb_fill_rounded_gradient(int x, int y, int w, int h, int r, uint32_t top, uint32_t bottom);
/* Alpha-blend a solid rect over current contents (alpha: 0..255). */
void fb_blend_rect(int x, int y, int w, int h, uint32_t color, int alpha);
/* Alpha-blend a rounded rect (glass panels, soft shadows). */
void fb_blend_rounded(int x, int y, int w, int h, int r, uint32_t color, int alpha);
/* In-place separable box blur of a rect (frosted-glass backdrops). */
void fb_blur_rect(int x, int y, int w, int h, int radius);
void fb_fill_circle(int cx, int cy, int r, uint32_t color);
/* Circle with a radial alpha falloff (wallpaper glows, halos). */
void fb_blend_circle_soft(int cx, int cy, int r, uint32_t color, int max_alpha);

/* Antialiased text (font_aa.c, 16x16 coverage grid). The cell stays
 * 8*scale px wide/tall so all GUI layout math is unchanged: scale 1
 * box-filters the grid, scale 2 uses it directly, above bilinear. */
void fb_draw_char(int x, int y, char c, uint32_t color, int scale);
void fb_draw_text(int x, int y, const char *s, uint32_t color, int scale);
int fb_text_width(const char *s, int scale);

#endif /* SKY_FRAMEBUFFER_H */
