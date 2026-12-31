/* Sky Kernel — Sky Shell entry point (kernel/subsystems/shell/). */
#ifndef SKY_SHELL_H
#define SKY_SHELL_H

/* Runs the interactive Sky Shell forever (keyboard + serial input).
 * Called by kernel_main() after driver initialisation at boot. */
void shell_run(void);

/* Execute one Sky Shell command line (mutable buffer; leading spaces
 * and the command word are parsed in place). Shared by the text
 * shell and the graphical desktop's Terminal app, so both run the
 * exact same command implementation. */
void shell_execute(char *line);

#endif /* SKY_SHELL_H */
