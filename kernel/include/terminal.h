/* Sky Kernel — unified console.
 * Every kernel message goes to BOTH the VGA screen and COM1 serial,
 * so the same boot can be watched in the QEMU window and captured
 * headlessly by scripts. kprintf supports %s %d %x %c %%. */
#ifndef SKY_TERMINAL_H
#define SKY_TERMINAL_H

void kputc(char c);
void kprint(const char *s);
void kprintf(const char *fmt, ...);
void kclear(void);

/* Graphics mode: once the framebuffer desktop owns the display, VGA
 * text writes stop (the framebuffer replaces that memory) while
 * serial output continues for headless/headed testing. */
void terminal_set_graphics(int on);
int terminal_graphics(void);

/* Output capture: while active, every character passed to kputc is
 * also appended to an internal buffer. The GUI terminal uses this to
 * render Sky Shell command output inside its window. Serial output
 * is NOT suppressed — headless tests keep working unchanged. */
void terminal_capture_begin(void);
const char *terminal_capture_end(void);

#endif /* SKY_TERMINAL_H */
