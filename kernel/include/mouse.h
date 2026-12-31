/* Sky Kernel — PS/2 mouse driver (auxiliary device on port 0x60).
 * Enables the pointing device, turns on packet streaming and
 * decodes the standard 3-byte PS/2 mouse protocol in polled mode
 * (the kernel has no IRQ/IDT yet — same polling model as the
 * keyboard driver). Coexists with the keyboard: mouse bytes are
 * the ones with status bit 5 set on port 0x64. */
#ifndef SKY_MOUSE_H
#define SKY_MOUSE_H

/* Screen dimensions used to clamp the cursor. Safe to call before
 * the framebuffer exists (defaults to 1024x768). */
void mouse_init(int screen_w, int screen_h);
/* Consume any pending packets. Non-blocking. */
void mouse_poll(void);
void mouse_get_state(int *x, int *y, int *buttons);

/* Button bits (PS/2 byte 0, bits 0..2). */
#define MOUSE_LEFT   0x01
#define MOUSE_RIGHT  0x02
#define MOUSE_MIDDLE 0x04

#endif /* SKY_MOUSE_H */
