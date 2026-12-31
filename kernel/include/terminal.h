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

#endif /* SKY_TERMINAL_H */
