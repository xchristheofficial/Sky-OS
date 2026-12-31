/* Sky Kernel — VGA text-mode driver.
 * Writes character+attribute cells at physical 0xB8000. Attribute
 * byte: high nibble background, low nibble foreground. The cursor
 * is programmed through the CRT controller ports 0x3D4/0x3D5 so
 * QEMU shows a real hardware cursor after every character. */

#include "vga.h"
#include "io.h"
#include "kstring.h"

#define VGA_MEM ((volatile uint16_t *)0xB8000)
#define CRT_INDEX 0x3D4
#define CRT_DATA  0x3D5

static unsigned g_row = 0, g_col = 0;
static uint8_t g_attr = 0x07; /* light grey on black */

static void vga_update_cursor(void) {
    uint16_t pos = (uint16_t)(g_row * VGA_WIDTH + g_col);
    outb(CRT_INDEX, 0x0F); outb(CRT_DATA, (uint8_t)(pos & 0xFF));
    outb(CRT_INDEX, 0x0E); outb(CRT_DATA, (uint8_t)((pos >> 8) & 0xFF));
}

static void vga_scroll(void) {
    if (g_row < VGA_HEIGHT) return;
    for (unsigned r = 1; r < VGA_HEIGHT; r++) {
        for (unsigned c = 0; c < VGA_WIDTH; c++) {
            VGA_MEM[(r - 1) * VGA_WIDTH + c] = VGA_MEM[r * VGA_WIDTH + c];
        }
    }
    for (unsigned c = 0; c < VGA_WIDTH; c++) {
        VGA_MEM[(VGA_HEIGHT - 1) * VGA_WIDTH + c] =
            (uint16_t)(((uint16_t)g_attr << 8) | ' ');
    }
    g_row = VGA_HEIGHT - 1;
}

void vga_init(void) {
    g_attr = (uint8_t)((VGA_BLACK << 4) | VGA_LIGHT_GREY);
    vga_clear();
}

void vga_clear(void) {
    for (unsigned i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        VGA_MEM[i] = (uint16_t)(((uint16_t)g_attr << 8) | ' ');
    }
    g_row = 0;
    g_col = 0;
    vga_update_cursor();
}

void vga_set_color(uint8_t fg, uint8_t bg) {
    g_attr = (uint8_t)(((bg & 0x0F) << 4) | (fg & 0x0F));
}

void vga_putc(char c) {
    if (c == '\n') {
        g_col = 0;
        g_row++;
    } else if (c == '\r') {
        g_col = 0;
    } else if (c == '\b') {
        if (g_col > 0) g_col--;
        else if (g_row > 0) { g_row--; g_col = VGA_WIDTH - 1; }
        VGA_MEM[g_row * VGA_WIDTH + g_col] = (uint16_t)(((uint16_t)g_attr << 8) | ' ');
    } else if (c == '\t') {
        g_col = (g_col + 8) & ~7u;
    } else if (c >= ' ') {
        VGA_MEM[g_row * VGA_WIDTH + g_col] =
            (uint16_t)(((uint16_t)g_attr << 8) | (uint8_t)c);
        g_col++;
    }
    if (g_col >= VGA_WIDTH) { g_col = 0; g_row++; }
    vga_scroll();
    vga_update_cursor();
}

void vga_write(const char *s) {
    while (*s) vga_putc(*s++);
}

void vga_set_cursor(unsigned row, unsigned col) {
    g_row = row < VGA_HEIGHT ? row : VGA_HEIGHT - 1;
    g_col = col < VGA_WIDTH ? col : VGA_WIDTH - 1;
    vga_update_cursor();
}

unsigned vga_cursor_row(void) {
    return g_row;
}
