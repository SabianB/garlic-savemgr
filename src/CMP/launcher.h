#ifndef GARLIC_LAUNCHER_H
#define GARLIC_LAUNCHER_H

/* Home screen web shortcut that opens the UI in the PS5 browser
 * (http://127.0.0.1:8082/). */
#define GARLIC_LAUNCHER_TITLE_ID "GRLC08082"

/* Install the shortcut if it is missing. Existing launcher files are left
 * untouched, so a user-customised icon or name survives restarts.
 * Returns 1 if installed now, 0 if already present, -1 on error. */
int garlic_launcher_install(void);

/* Same as garlic_launcher_install() on a detached thread, so a slow or
 * failing installer never delays the web server. */
void garlic_launcher_install_async(void);

#endif
