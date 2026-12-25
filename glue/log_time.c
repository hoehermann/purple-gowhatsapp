/*
 * The times of the lines of Pidgin's HTML logs, as libpurple writes them by the locale.
 */
#include "gowhatsapp.h"
#include "log_time.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The locale's mark of the morning or of the afternoon (%p), as libpurple writes a log's times
 * (%X, in UTF-8); empty in a 24-hour locale
 */
static char *day_half_mark(int hour) {
    struct tm at = {0};
    at.tm_hour = hour;
    at.tm_mday = 1;
    at.tm_year = 100;
    return g_strdup(purple_utf8_strftime("%p", &at));
}

/*
 * The time of day a logged line's time gives: its last three numbers, whatever between them
 * (04:45:17, 04시 45분 17초), a date before them or not, and in a 12-hour locale the locale's
 * mark of the afternoon or the morning before or after them (as AM or PM, if not the locale's)
 */
static gboolean logged_clock(const char *start, const char *end, int *h, int *m, int *s, GDate *date) {
    char *text = g_strndup(start, end - start);
    int numbers[3] = {0};
    const char *starts[3] = {NULL};
    int found_numbers = 0;
    const char *clock_end = NULL;
    for (const char *p = text; *p != '\0'; p++) {
        if (g_ascii_isdigit(*p) && (p == text || !g_ascii_isdigit(p[-1]))) {
            numbers[0] = numbers[1];
            numbers[1] = numbers[2];
            numbers[2] = (int)strtol(p, NULL, 10);
            starts[0] = starts[1];
            starts[1] = starts[2];
            starts[2] = p;
            found_numbers++;
            for (clock_end = p; g_ascii_isdigit(*clock_end); clock_end++) {
            }
        }
    }
    gboolean found = found_numbers >= 3 && numbers[0] <= 23 && numbers[1] <= 59 && numbers[2] <= 60;
    if (found) {
        *h = numbers[0];
        *m = numbers[1];
        *s = numbers[2];
    }
    char *pm = day_half_mark(13);
    char *am = day_half_mark(1);
    if (found && found_numbers > 3 && date != NULL) {
        /*
         * A date before the time (a message logged later than it came, %x %X): read as the
         * locale writes it, without a mark of the afternoon or the morning
         */
        char *date_text = g_strndup(text, starts[0] - text);
        for (int i = 0; i < 2; i++) {
            const char *mark = i == 0 ? pm : am;
            char *at = mark[0] != '\0' ? strstr(date_text, mark) : NULL;
            if (at != NULL) {
                memset(at, ' ', strlen(mark));
            }
        }
        g_date_set_parse(date, date_text);
        g_free(date_text);
    }
    if (found && *h <= 12) {
        gboolean afternoon = FALSE, morning = FALSE;
        if (pm[0] != '\0' && !purple_strequal(pm, am)) {
            afternoon = strstr(text, pm) != NULL;
            morning = !afternoon && am[0] != '\0' && strstr(text, am) != NULL;
        }
        if (!afternoon && !morning) {
            const char *after = clock_end;
            while (g_ascii_isspace(*after)) {
                after++;
            }
            afternoon = g_ascii_tolower(*after) == 'p';
            morning = g_ascii_tolower(*after) == 'a';
        }
        if (afternoon && *h < 12) {
            *h += 12;
        } else if (morning && *h == 12) {
            *h = 0;
        }
    }
    g_free(pm);
    g_free(am);
    g_free(text);
    return found;
}

static time_t logged_time(const char *path, const char *line, gboolean *has_date) {
    char *base = g_path_get_basename(path);
    time_t when = 0;
    // the log's begun, as libpurple reads its name (2026-11-01.011000-0500EST.html), the zone's offset with it
    struct tm begun;
    long offset = PURPLE_NO_TZ_OFF;
    const char *rest = NULL;
    purple_str_to_time(base, FALSE, &begun, &offset, &rest);
    if (rest != NULL && offset != PURPLE_NO_TZ_OFF) {
        int year = begun.tm_year + 1900, month = begun.tm_mon + 1, day = begun.tm_mday;
        int hour = begun.tm_hour, minute = begun.tm_min, second = begun.tm_sec;
        const char *time_start = strstr(line, LOG_TIME_START);
        const char *time_end = time_start != NULL ? strstr(time_start, LOG_TIME_END) : NULL;
        int h = hour, m = minute, s = second;
        GDate *date = g_date_new();
        if (time_end != NULL) {
            logged_clock(time_start + strlen(LOG_TIME_START), time_end, &h, &m, &s, date);
        }
        // a line's own date, as given; else the log's
        gboolean dated = g_date_valid(date);
        *has_date = dated;
        if (dated) {
            year = g_date_get_year(date);
            month = g_date_get_month(date);
            day = g_date_get_day(date);
        }
        g_date_free(date);
        if (g_date_valid_dmy(day, month, year)) {
            // by hand, for GLib 2.24, as the Windows build has it: 719163 is January 1, 1970
            GDate *written = g_date_new_dmy(day, month, year);
            when = ((time_t)g_date_get_julian(written) - 719163) * 24 * 3600 + h * 3600 + m * 60 + s - offset;
            g_date_free(written);
            if (!dated && hour * 3600 + minute * 60 + second - (h * 3600 + m * 60 + s) > 20 * 60) {
                // past midnight, in a log begun the day before: libpurple gives the date with a
                // time over 20 minutes old, so a message come late is no earlier than that
                when += 24 * 3600;
            }
        }
    }
    g_free(base);
    return when;
}

time_t gowhatsapp_logged_time(const char *path, const char *line) {
    gboolean has_date = FALSE;
    return logged_time(path, line, &has_date);
}

// what libpurple logs without its date is no older than this, with a minute for clocks that differ
#define UNDATED_AT_MOST (21 * 60)

time_t gowhatsapp_logged_time_in_turn(const char *path, const char *line, time_t *latest) {
    gboolean has_date = FALSE;
    time_t when = logged_time(path, line, &has_date);
    if (when == 0) {
        return 0;
    }
    if (!has_date && *latest - when > UNDATED_AT_MOST) {
        // too long before what is logged already: of a later day, the first it can be
        const time_t day = 24 * 3600;
        when += (*latest - UNDATED_AT_MOST - when + day - 1) / day * day;
    }
    *latest = MAX(*latest, when);
    return when;
}
