#pragma once
#include <stddef.h>

// The apps' own lines (what an app with a window prints) go to the system
// log from a thread: the log may be slow (QEMU's debug port takes 150 KB a
// second) and the desktop must not wait for it. An app that writes more than
// the log takes loses the lines in excess, and the log says how many.
void sl_app_log(const char *title, const char *line, size_t len);
