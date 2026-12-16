#ifndef GOWHATSAPP_LOG_TIME_H
#define GOWHATSAPP_LOG_TIME_H

#include <time.h>

// A line's time, as libpurple's HTML logger writes it before the sender
#define LOG_TIME_START "<span style=\"font-size: smaller\">("
#define LOG_TIME_END ")</span>"

/*
 * When a line of an HTML log was written: the log's date and zone, from its file's name, and the
 * line's own time (and date, if it has one) as the locale writes them; 0 if not known
 */
time_t gowhatsapp_logged_time(const char *path, const char *line);

#endif
