/* Sky Kernel — native graphical desktop (window manager + apps).
 * Runs on the linear framebuffer (kernel/drivers/framebuffer.c)
 * with PS/2 keyboard + mouse and the COM1 serial console. The
 * Terminal app executes the same Sky Shell commands as the text
 * shell (shell_execute), so headless serial tests keep working
 * when the desktop owns the display. */
#ifndef SKY_GUI_H
#define SKY_GUI_H

/* Boots the splash screen, then the desktop. Never returns
 * (shutdown/reboot leave through the power ports). */
void gui_run(void);

#endif /* SKY_GUI_H */
