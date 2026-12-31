/* The clock display where a model has none (display.h).  No settings exist for it here (settings.c present()),
 * so nothing asks these; they answer for the linker. */
#include "display.h"
#include <stdio.h>
#include <string.h>

int  display_present(void) { return 0; }
void display_start(void) {}
void display_shutdown(void) {}
int  display_on(int set) { return set >= 0 ? 0 : 0; }
int  display_level(int set) { return set >= 0 ? 0 : 0; }
int  display_mode(int set) { return set >= 0 ? 0 : DISPLAY_CLOCK; }
int  display_timers(int set) { return set >= 0 ? 0 : 0; }
int  display_auto(int set) { return set >= 0 ? 0 : 0; }
int  display_least(int set) { return set >= 0 ? 0 : 0; }
int  display_12h(int set) { return set >= 0 ? 0 : 0; }
int  display_show(const char *text, int hold_s, char *err, size_t cap)
{
    (void)text; (void)hold_s;
    snprintf(err, cap, "this Echo has no clock display");
    return -1;
}
int  display_text_valid(const char *text) { (void)text; return 0; }
int  display_text_show(const char *utf8, int timeout_s, int uppercase)
{
    (void)utf8; (void)timeout_s; (void)uppercase;
    return -1;
}
int  display_uppercase(int set) { return set >= 0 ? 0 : 1; }
int  display_scroll_speed(int set) { return set >= 0 ? 0 : DISPLAY_SCROLL_DEFAULT; }
void display_music_playing(int source, int on) { (void)source; (void)on; }
int  display_music_title(int source, const char *artist, const char *title)
{
    (void)source; (void)artist; (void)title;
    return -1;
}
void display_volume(int level) { (void)level; }
int  display_assist_show(const char *utf8, int timeout_s) { (void)utf8; (void)timeout_s; return -1; }
void display_assist_clear(void) {}
