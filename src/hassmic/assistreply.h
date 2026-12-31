#ifndef ASSISTREPLY_H
#define ASSISTREPLY_H
#include <stddef.h>

/* The Assist reply's facts on the Cheesecake matrix display (the display_assist_replies setting,
 * docs/wiki/Matrix-display.md).  The reply text Home Assistant's pipeline speaks is parsed
 * conservatively: only the facts the reply plainly states are shown — a temperature with its
 * weather symbol (☀ 12°C), a day's high and low (☀ ↑12°C ↓3°C), a humidity or a battery level
 * (45%) — in German and English; anything else leaves the display to the clock.  The
 * question (what was asked, may be NULL) only decides what a bare percentage means. */

/* What the reply plainly states into out (UTF-8, at most cap - 1 bytes plus the NUL); 1 when there
 * was something to show, 0 when there was not.  Pure: no display, no settings; held to the glyph
 * map in devices/cheesecake/LEDSegmentConfig.json by tests/unit/assistreply_test.c. */
int assist_reply_extract(const char *reply, const char *question, char *out, size_t cap);

/* Renders what assist_reply_extract found through display.c; 1 when something showed, 0 when there was
 * nothing to show or no display, -1 when the display refused it.  The fact stays until
 * display_assist_clear (the reply's playback ended).  Only called with the setting on. */
int assist_reply_render(const char *reply, const char *question);

#endif