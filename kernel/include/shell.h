/* Sky Kernel — Sky Shell entry point (kernel/subsystems/shell/). */
#ifndef SKY_SHELL_H
#define SKY_SHELL_H

/* Runs the interactive Sky Shell forever (keyboard + serial input).
 * Called by kernel_main() after driver initialisation at boot. */
void shell_run(void);

#endif /* SKY_SHELL_H */
