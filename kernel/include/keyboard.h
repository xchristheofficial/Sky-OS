/* Sky Kernel — PS/2 keyboard driver (controller ports 0x60/0x64).
 * Polls scancode set 1 and translates it to ASCII (US layout),
 * tracking shift/caps-lock and swallow­ing key-release codes.
 * This is the keyboard QEMU gives the guest window on boot. */
#ifndef SKY_KEYBOARD_H
#define SKY_KEYBOARD_H

void keyboard_init(void);
/* Non-blocking: returns an ASCII byte, 0 if no complete key, or a
 * negative code for special keys (see KEY_* below). */
int keyboard_getc(void);
/* Blocking read used by the shell when the serial port is idle. */
char keyboard_getchar(void);

#define KEY_ESC     (-1)
#define KEY_BACKSPACE (-2)
#define KEY_ENTER   (-3)
#define KEY_UP      (-4)
#define KEY_DOWN    (-5)
#define KEY_LEFT    (-6)
#define KEY_RIGHT   (-7)
#define KEY_CTRL_C  (-8)
#define KEY_CTRL_V  (-9)
#define KEY_CTRL_X  (-10)
#define KEY_CTRL_F  (-11)
#define KEY_CTRL_Z  (-12)
#define KEY_CTRL_Y  (-13)

#endif /* SKY_KEYBOARD_H */
