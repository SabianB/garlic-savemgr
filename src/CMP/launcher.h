#ifndef GARLIC_LAUNCHER_H
#define GARLIC_LAUNCHER_H

#include <stddef.h>

/* Home screen web shortcut that opens the UI in the PS5 browser
 * (http://127.0.0.1:8082/). */
#define GARLIC_LAUNCHER_TITLE_ID "GRLC08082"

/* Install the shortcut if it is missing. Existing launcher files are never
 * overwritten, so a user-customised icon or name survives restarts. With
 * force, the app is registered again even if its files already exist.
 * Returns 1 if installed now, 0 if already present, -1 on error. */
int garlic_launcher_install(int force);

/* Last install result as a human-readable line. */
void garlic_launcher_status(char *buf, size_t len);

/* garlic_launcher_install(0) on a detached thread, so a slow or failing
 * installer never delays the web server. Failures raise a notification. */
void garlic_launcher_install_async(void);

#endif
