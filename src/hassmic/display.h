/* The clock display of the Echo Dot 5 with clock (cheesecake): a matrix of 107 dots in 5 rows behind three LED
 * driver chips (board.display_chips: one of three kinds).  See display.c for what was measured; display_none.c where a model has none.
 *
 * The settings reach it (settings.c, Home Assistant's entities and the settings page): "clock_display" on or off,
 * "clock_brightness" its level, "clock_face" what it shows when idle (the time, or the last thing shown -- a
 * temperature an automation sends), "clock_timers" whether a running timer counts on it (its last hour; a dot before), "clock_auto_brightness"
 * whether the room's light sets the level, "clock_darkest" how low that goes, "clock_12h" the twelve-hour clock.
 * The "clock_show" action (proto_esphome.c) puts text on it: a temperature with its unit, a
 * weather icon's name, or both. */
#ifndef DISPLAY_H
#define DISPLAY_H
#include <stddef.h>

enum { DISPLAY_CLOCK = 0, DISPLAY_TEMPERATURE };   /* what the face shows when nothing else does */

int  display_present(void);               /* this Echo has the display, and root gave us its files */
void display_start(void);                /* after the settings are loaded (main.c): it draws at once */
void display_shutdown(void);             /* the dots off, for good (main.c's exit and SIGTERM) */
int  display_on(int set);                /* "clock_display", on by default; -1 reads */
int  display_level(int set);              /* "clock_brightness" 0..100, the owner's; setting it turns auto off; -1 reads */
int  display_mode(int set);              /* "clock_face": DISPLAY_*; -1 reads */
int  display_timers(int set);            /* "clock_timers", on by default; -1 reads */
int  display_auto(int set);              /* "clock_auto_brightness", on by default; -1 reads */
int  display_least(int set);             /* "clock_darkest" 1..100: the level auto brightness never goes under; -1 reads */
/* "clock_show": TEXT (space-separated tokens: digits, '-', '.', 'C', 'F', the degree as "°", and an icon's
 * name -- sun, cloud, partly, rain, storm, snow, fog) drawn across the whole matrix, centred.  HOLD_S seconds,
 * then the face again; 0: kept, for the temperature face to show in turns with the time until another show.
 * 0 ok, -1: ERR says why. */
int  display_show(const char *text, int hold_s, char *err, size_t cap);
int  display_12h(int set);             /* "clock_12h": the twelve-hour clock; -1 reads */

/* Free text the daemon draws itself (displaytext.c, its glyph map from LEDSegmentConfig.json): the matrix text (web,
 * Home Assistant) and the Assist replies.  UTF-8, at most 255 bytes; TIMEOUT_S seconds it stays (0: as long as its
 * width needs, displaytext.h's display_line_auto_ms); UPPERCASE: auto-generated text in capitals when "display_uppercase"
 * is on (manual text passes 0).  Timers and clock_show's hold come first, then this, then the face.  0 ok, -1 refused. */
int  display_text_show(const char *utf8, int timeout_s, int uppercase);
int  display_text_valid(const char *utf8); /* what display_text_show takes */
int  display_uppercase(int set);           /* "display_uppercase", on by default; -1 reads */
/* "display_scroll_speed", columns per second; the marquee and the text's own duration follow it (default 6) */
#define DISPLAY_SCROLL_MIN 1
#define DISPLAY_SCROLL_MAX 20
#define DISPLAY_SCROLL_DEFAULT 6
int  display_scroll_speed(int set);        /* -1 reads */
/* Assist replies (assistreply.c's facts: symbols, digits, °C/%): like display_text_show, its own kind so that a new
 * run, a cancel or an error takes only the reply's text away, never a manual matrix text.  TIMEOUT_S as for
 * display_text_show, or -1: held until display_assist_clear (proto_esphome.c: from TTS_START until the reply's
 * playback ends).  display_assist_clear does nothing when a manual text has replaced it since. */
int  display_assist_show(const char *utf8, int timeout_s);
void display_assist_clear(void);

/* Music on the clock: one source shows at a time (a source's start clears the other's title, so no stale title
 * survives a switch).  TITLE: "Artist - Title", uppercased when "display_uppercase" is on; a title that fits is shown
 * still and a longer one scrolls one full pass, then the face returns (3 s when it fits; a new title, a new track,
 * shows it again); an empty title clears the source's (0, -1 refused: too long or not UTF-8, and the old title
 * cleared).  On = 0 while it was playing: the pause mark for two seconds, then the face (or what is below). */
#define DISPLAY_MUSIC_SENDSPIN 1
#define DISPLAY_MUSIC_A2DP 2
void display_music_playing(int source, int on);
int  display_music_title(int source, const char *artist, const char *title);   /* -1: refused or not the active source */
void display_volume(int level);           /* 0..100: the level for 3 s, then what showed before (timers stay above) */

/* Parts of display.c for the unit test.  Stock's brightness table (led_display_config.json): per step what a lit dot's
 * frame value, the brightness file and the global file get, for a driver (its driver_name) and the cap colour (idme
 * alsparams capcolor; -1 or one it does not know: the lowest of each step).  0, or -1 */
#define DISPLAY_STEPS 133
struct display_duty { unsigned char frame, bright, global; };
int  display_table(const char *json, size_t n, const char *driver, int capcolor, struct display_duty out[DISPLAY_STEPS]);
int  display_auto_level(float lux, int was, int least);     /* least..100 for the room's light; was: the level shown, -1 none */
#endif
