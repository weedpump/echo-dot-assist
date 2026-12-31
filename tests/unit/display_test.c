/* The clock display (display.c) on stand-ins of the LED class's files: which driver is taken, stock's brightness table,
 * the map (one dot after another against the walk in display.c's head), levels, a write that fails, another's writing
 * over ours, timers, and no waiting for a fade in the settings' functions.  Linked with stubs of the core. */
#include "../../src/hassmic/board.h"
#include "../../src/hassmic/core.h"
#include "../../src/hassmic/clock.h"
#include "../../src/hassmic/assistreply.h"
#include "../../src/hassmic/display.h"
#include "../../src/hassmic/displaytext.h"
#include "../../src/hassmic/ringlive.h"
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails;
static void check(int ok, const char *fmt, ...)
{
    va_list a; va_start(a, fmt); printf(ok ? "ok   " : "FAIL "); vprintf(fmt, a); va_end(a); printf("\n"); fflush(stdout); fails += !ok;
}

/* ---- the core's side */
pthread_mutex_t core_lock = PTHREAD_MUTEX_INITIALIZER;
static int ringing, running, unlocked; static long long left; static _Atomic float lux = NAN; static int cap = 1;
#define LOOK (CHECK_S * 1000)                      /* the Makefile's, for display.c too */
static long long ends;                             /* the timer runs: when it ends */
static long long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static void held(void) { if (!pthread_mutex_trylock(&core_lock)) { unlocked = 1; pthread_mutex_unlock(&core_lock); } }
int core_timers_ringing(char *n, size_t c) { (void)n; (void)c; held(); return ringing; }
int core_timer_next(char *n, size_t c, unsigned *t, long long *l) { (void)n; (void)c; (void)t; held(); *l = ends ? ends - ms() : left; return running; }
float core_lux(void) { return lux; }
static _Atomic int synced = 1;
int clock_synced(void) { return synced; }
static _Atomic int zoned = 1;
int clock_zone_set(void) { return zoned; }
int ringlive_capcolor(void) { return cap; }
const struct board board = { .display_chips = (const struct display_chip[]){ { "lp5036", "lp5036_led_class_frame", NULL },
    { "is31fl3246", "is31fl3246", "device/global_current" }, { "aw21036", "aw21036", "device/whitebalance" }, { 0 } } };

/* ---- the files */
static char dir[60];
static void put(const char *p, const char *t) { FILE *f = fopen(p, "w"); if (f) { fputs(t, f); fclose(f); } }
static char *get(const char *p) { static char b[4][128]; static int i; char *o = b[i++ & 3]; FILE *f = fopen(p, "r"); *o = 0; if (f) { if (!fgets(o, 128, f)) *o = 0; fclose(f); } o[strcspn(o, "\n")] = 0; return o; }
static const char *file(const char *led, int frame, const char *what) { static char b[4][200]; static int i; char *o = b[i++ & 3]; snprintf(o, 200, "%s/%s:frame_%d/%s", dir, led, frame, what); return o; }
static void driver(const char *led, const char *global)
{
    for (int i = 0; i < 3; i++) {
        char p[200]; snprintf(p, sizeof p, "%s/%s:frame_%d", dir, led, i); mkdir(p, 0755);
        snprintf(p, sizeof p, "%s/%s:frame_%d/device", dir, led, i); mkdir(p, 0755);
        put(file(led, i, "frame"), "\n"); put(file(led, i, "brightness"), "77\n");
        if (global) put(file(led, i, global), "1 1 1\n");
    }
}

/* a table as stock's: per driver and colour 133 rows; frame value f, brightness 1 + i, global 100 + i */
static char js[400000]; static size_t jlen;
static void row(const char *color, int f, int global, int last)
{
    jlen += (size_t)sprintf(js + jlen, "\"%s\":[", color);
    for (int i = 0; i < DISPLAY_STEPS; i++) {
        jlen += (size_t)sprintf(js + jlen, "%s{\"intensity\":%d,\"brightness\":%d", i ? "," : "", f, 1 + i);
        if (global) jlen += (size_t)sprintf(js + jlen, ",\"global_br\":%d", 100 + i);
        jlen += (size_t)sprintf(js + jlen, "}");
    }
    jlen += (size_t)sprintf(js + jlen, last ? "]" : "],");
}
static void table(void)
{
    static const char *const d[] = { "lp5036_led_class_frame", "is31fl3246", "aw21036" };
    jlen = (size_t)sprintf(js, "{\"cap_color\":[{\"color\":\"glacier\",\"cap_color_number\":1},{\"color\":\"cloud\",\"cap_color_number\":2}],\"led_driver\":[");
    for (int i = 0; i < 3; i++) {
        jlen += (size_t)sprintf(js + jlen, "%s{\"driver_name\":\"%s\",\"brightness_table\":{", i ? "," : "", d[i]);
        row("glacier", 0xa0 + i, i > 0, 0); row("cloud", 0x60 + i, i > 0, 1);
        jlen += (size_t)sprintf(js + jlen, "}}");
    }
    jlen += (size_t)sprintf(js + jlen, "]}");
    char p[200]; snprintf(p, sizeof p, "%s/led_display_config.json", dir); put(p, js);
}

static int until(int (*f)(void), int ms) { for (int i = 0; i < ms / 10; i++) { if (f()) return 1; usleep(10000); } return f(); }

/* the lit dots as the picture: row 0..4, columns 0..20 and the two at the far right (21), read back out of the frames by
 * the walk as display.c's head words it: one chain, column by column, the left chip from its channel 1 on */
static const char *led; static int value;           /* a lit dot's */
static int dot(int r, int c)
{
    int n = c < 21 ? c * 5 + r : r == 0 ? 105 : r == 4 ? 106 : -1;      /* the dot's place in the chain */
    if (n < 0) return 0;
    n += 1;                                         /* the left chip's channel 0 is wired to nothing */
    char h[3] = { 0 }; const char *t = get(file(led, n / 36, "frame"));
    if (strlen(t) != 72) return -1;
    memcpy(h, t + n % 36 * 2, 2);
    int v = (int)strtol(h, NULL, 16);
    return !v ? 0 : v == value ? 1 : -1;            /* -1: a fade's */
}
static int level_of(int r, int c)                   /* the dot's value as written; -1: no whole frame there */
{
    int n = (c < 21 ? c * 5 + r : 105) + 1; char h[3] = { 0 }; const char *t = get(file(led, n / 36, "frame"));
    if (strlen(t) != 72) return -1;
    memcpy(h, t + n % 36 * 2, 2);
    return (int)strtol(h, NULL, 16);
}
static int only_dot(void) { for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) if (dot(r, c)) return 0; return dot(0, 21) == 1; }
static char want_pic[5][23];
static int pic(void)
{
    for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) if (dot(r, c) != (want_pic[r][c] == '#')) return 0;
    return 1;
}
static void want(const char *a, const char *b, const char *c, const char *d, const char *e)
{
    const char *l[5] = { a, b, c, d, e }; for (int i = 0; i < 5; i++) snprintf(want_pic[i], 23, "%-21s", l[i]);
}
/* the free-text layers (display.c + displaytext.c): the glyph map copied into the fake LED folder, the expected
 * picture from displaytext itself (its layout and glyphs are displaytext_test.c's), so what is checked here is the
 * layer, its timing, priorities and the return to the face */
static struct display_font tfont;
static void tfont_copy(void)
{
    FILE *in = fopen("devices/cheesecake/LEDSegmentConfig.json", "rb"), *out;
    char p[200]; snprintf(p, sizeof p, "%s/LEDSegmentConfig.json", dir);
    if (!in || !(out = fopen(p, "wb"))) { if (in) fclose(in); fails++; return; }
    char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in))) if (fwrite(b, 1, n, out) != n) { fails++; break; }
    fclose(in); fclose(out);
}
static int tfont_load(void)
{
    char p[200]; snprintf(p, sizeof p, "%s/LEDSegmentConfig.json", dir);
    FILE *f = fopen(p, "rb"); if (!f) return -1;
    static char js[1 << 18]; size_t n = fread(js, 1, sizeof js - 1, f); fclose(f); js[n] = 0;
    return display_font_load(&tfont, js, n);
}
static int canvas_is_line(const struct display_line *l, int shift)
{
    unsigned char c[5][21]; memset(c, 0, sizeof c);
    display_line_draw(l, shift, c);
    for (int r = 0; r < 5; r++) for (int x = 0; x < 21; x++) if (dot(r, x) != c[r][x]) return 0;
    return 1;
}
static int canvas_is(const char *text, int upper, int shift)
{
    struct display_line l;
    if (display_line_build(&tfont, text, upper, &l)) return 0;
    return canvas_is_line(&l, shift);
}
static int canvas_some_shift(const char *text, int upper)
{
    struct display_line l;
    if (display_line_build(&tfont, text, upper, &l)) return 0;
    int cycle = l.width + DISPLAY_SCROLL_GAP;
    if (!display_line_scrolls(&l)) return canvas_is_line(&l, 0);
    for (int sh = 0; sh < cycle; sh++) if (canvas_is_line(&l, sh)) return 1;
    return 0;
}
static int settled(void) { for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) if (dot(r, c) < 0) return 0; return 1; }
static int wait_canvas(const char *text, int upper, int shift, int ms)
{
    for (int i = 0; i < ms / 20; i++) { if (settled() && canvas_is(text, upper, shift)) return 1; usleep(20000); }
    return settled() && canvas_is(text, upper, shift);
}
static int wait_scroll(const char *text, int upper, int ms)
{
    for (int i = 0; i < ms / 20; i++) { if (settled() && canvas_some_shift(text, upper)) return 1; usleep(20000); }
    return settled() && canvas_some_shift(text, upper);
}
static int wait_away(const char *text, int upper, int ms)
{
    for (int i = 0; i < ms / 20; i++) { if (settled() && !canvas_some_shift(text, upper)) return 1; usleep(20000); }
    return settled() && !canvas_some_shift(text, upper);
}
static int dark(void) { for (int i = 0; i < 3; i++) { const char *t = get(file(led, i, "frame")); if (strlen(t) != 72 || strspn(t, "0") != 72) return 0; } return 1; }
static int bright_want; static int bright(void) { for (int i = 0; i < 3; i++) if (atoi(get(file(led, i, "brightness"))) != bright_want) return 0; return 1; }
static int whole(void) { return strlen(get(file(led, 0, "frame"))) == 72 && strlen(get(file(led, 1, "frame"))) == 72; }

/* one Echo: a process and a folder of its own, since display.c looks for its driver once; all at once, they mostly wait */
static void echo(void (*f)(void), const char *name, const char *global, const char *without)
{
    static int n; char p[200], top[60]; snprintf(top, sizeof top, "%s", dir);
    snprintf(dir, sizeof dir, "%.40s/%d", top, n++); mkdir(dir, 0755); table();
    if (name) driver(name, global);
    if (without) { snprintf(p, sizeof p, "%s/%s", dir, without); if (unlink(p)) fails++; }
    setenv("HASSMIC_FAKE_DISPLAY", dir, 1); setenv("HASSMIC_LED_ROOT", dir, 1);
    pid_t k = fork();
    if (!k) { fails = 0; f(); _exit(fails > 100 ? 100 : fails); }
    if (k < 0) fails++;
    snprintf(dir, sizeof dir, "%s", top);
}

static void run(const char *name, const char *global, int f)
{
    led = name; value = f; char e[80];
    check(display_present(), "%s: found", name);
    display_auto(0); display_timers(0); display_start();
    check(!display_show("21\u00b0C sun", 60, e, sizeof e), "%s: a text taken", name);
    /* 21°C sun: 3+1+3+1+1+1+3+1+5 = 19 columns, from column 1; the "1" mid-slot */
    want(" ###  #  # ### # # #", "   #  #    #    ###", " ###  #    #   ## ##", " #    #    #    ###", " ###  #    ### # # #");
    check(until(pic, 3000), "%s: 21\u00b0C sun, dot for dot, at the table's frame value %02x", name, f);
    bright_want = 133; check(until(bright, 1000), "%s: level 100: the table's top step in the brightness files", name);
    if (global) check(!strcmp(get(file(name, 0, global)), "232 232 232") && !strcmp(get(file(name, 2, global)), "232 232 232"), "%s: the global value three times, as stock's HAL", name);
    display_level(50); bright_want = 67; check(until(bright, 1500), "%s: level 50: step 66", name);
    check(display_auto(-1) == 0 && display_level(-1) == 50, "%s: a level of its own", name);
    display_level(1); bright_want = 2; check(until(bright, 1500), "%s: level 1: step 1", name);
    display_level(0); check(until(dark, 1500), "%s: level 0: dark", name);
    bright_want = 0; check(until(bright, 500), "%s: level 0: brightness 0", name);
}
static void lp(void) { run("lp5036", NULL, 0xa0); }
static void is31(void) { run("is31fl3246", "device/global_current", 0xa1); }

static void aw(void)
{
    char e[80];
    run("aw21036", "device/whitebalance", 0xa2);
    display_level(100); check(until(pic, 3000), "back at level 100");

    /* somebody else draws: ours again at the next look */
    put(file(led, 1, "frame"), "000000000000000000000000000000000000000000000000000000000000000000000000\n"); put(file(led, 1, "device/whitebalance"), "1 1 1\n");
    check(until(pic, 7000) && !strcmp(get(file(led, 1, "device/whitebalance")), "232 232 232"), "another's writing over ours: written again");

    /* and what is written while the dots dissolve after a new level: not taken for ours */
    display_level(70); usleep(150000); put(file(led, 0, "brightness"), "3\n"); bright_want = 1 + (70 * 132 + 50) / 100;
    check(until(bright, 7500), "a level written over in the middle of a fade: found");
    /* and one who keeps at it: not fought at every look, but ours again once they are done */
    display_level(50); bright_want = 1 + (50 * 132 + 50) / 100; check(until(bright, 3000), "level 50");
    int fights = 0; for (long long to = ms() + 9 * LOOK; ms() < to; usleep(10000)) if (atoi(get(file(led, 1, "brightness")))) { put(file(led, 1, "brightness"), "0\n"); fights++; }
    check(fights >= 4 && fights <= 7, "another who keeps writing: ours a few times, then a rest (%d)", fights);
    check(until(bright, 14 * LOOK), "and ours again after it, with no new level");
    display_level(100);

    /* a display off and on */
    display_on(0); check(until(dark, 1500), "off: dark");
    display_on(1); check(until(pic, 3000), "on again");

    /* a setting never waits for a fade, nor for the core's lock taken elsewhere */
    display_show("cloud", 60, e, sizeof e); usleep(50000);
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < 6; i++) { pthread_mutex_lock(&core_lock); display_mode(-1); display_level(100); pthread_mutex_unlock(&core_lock); }
    clock_gettime(CLOCK_MONOTONIC, &b);
    check((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000 < 100, "the settings do not wait for a fade");

    /* stock's font where the text fits in it: 21\u00b0C = 4+1+3+1+2+1+4 = 16 columns from column 2 */
    display_show("21\u00b0C", 60, e, sizeof e);
    want("  ####   # ##  ##", "     #   # ## #  #", "  ####   #    #", "  #      #    #  #", "  ####   #     ##");
    check(until(pic, 3000) && !dot(0, 21), "21\u00b0C alone: stock's wide digits, no timer's dot");

    /* timers, as stock: over the text, minutes and seconds about the colon in the middle, the dot at the top right */
    pthread_mutex_lock(&core_lock); running = 1; left = 64500; pthread_mutex_unlock(&core_lock);
    usleep(1200000); check(pic() && !dot(0, 21), "timers switched off: the text, no dot");
    display_timers(1);
    want(" ####   #   #### ####", " #  #   # # #  # #", " #  #   #   #  # ####", " #  #   # # #  #    #", " ####   #   #### ####");
    check(until(pic, 1500) && dot(0, 21) == 1 && !dot(4, 21), "a running timer counts: 01:05, its dot lit");
    /* counted off by the timer's own seconds: 01:04, 01:03 each a second long, whatever the wall clock's */
    pthread_mutex_lock(&core_lock); ends = ms() + 64500; pthread_mutex_unlock(&core_lock);
    want(" ####   #   #### #  #", " #  #   # # #  # #  #", " #  #   #   #  # ####", " #  #   # # #  #    #", " ####   #   ####    #");
    long long from = until(pic, 2500) ? ms() : 0;
    want(" ####   #   #### ####", " #  #   # # #  #    #", " #  #   #   #  # ####", " #  #   # # #  #    #", " ####   #   #### ####");
    int ok = from && until(pic, 1500); long long took = ms() - from;
    check(ok && llabs(ends - ms() - 63000) < 300 && took > 700 && took < 1300, "each second when the timer's own begins (%lld ms)", took);
    pthread_mutex_lock(&core_lock); ends = 0; left = 3599999; pthread_mutex_unlock(&core_lock);
    want("#### ####   #### ####", "#    #  # # #    #  #", "#### ####   #### ####", "   #    # #    #    #", "####    #   ####    #");
    check(until(pic, 2500), "just under an hour: 59:59");
    pthread_mutex_lock(&core_lock); left = 3600000; pthread_mutex_unlock(&core_lock);
    want("  ####   # ##  ##", "     #   # ## #  #", "  ####   #    #", "  #      #    #  #", "  ####   #     ##");
    check(until(pic, 3000) && dot(0, 21) == 1, "an hour and more: what showed before, and the dot");
    pthread_mutex_lock(&core_lock); running = 0; ringing = 1; pthread_mutex_unlock(&core_lock);
    want("#### ####   #### ####", "#  # #  # # #  # #  #", "#  # #  #   #  # #  #", "#  # #  # # #  # #  #", "#### ####   #### ####");
    /* stock's pulse: 416 ms lit, 617 out, 83 dark, 333 in, the dot steady.  Timed over two rounds, from the end of a dark */
    check(until(pic, 3000) && until(only_dot, 3000) && until(pic, 1500), "a ringing one: 00:00 pulses");
    int lit = 0, off = 0, mid = 0, steady = 1, n = 0, down = 0, up = 0, was = value;
    for (long long at = ms(), last = at, t; (t = ms()) < at + 2 * 1449; usleep(3000), last = t) {
        int v = level_of(0, 0), d = (int)(t - last);
        if (v < 0) continue;                        /* caught in the middle of a write */
        if (v == value) lit += d; else if (!v) off += d; else mid += d;
        if (v < was) down++;
        if (v > was) up++;
        was = v; n++;
        if (level_of(0, 21) != value) steady = 0;
    }
    check(n > 100 && lit > 700 && lit < 1100 && off > 100 && off < 420 && mid > 1500 && mid < 2100, "in stock's times (lit %d ms, dark %d, between %d)", lit, off, mid);
    check(down >= 24 && up >= 12, "in small steps (%d down, %d up)", down, up);
    check(steady, "the dot at the top right stays lit");
    pthread_mutex_lock(&core_lock); ringing = 0; pthread_mutex_unlock(&core_lock);
    check(!unlocked, "the timers are only read with the core's lock held");

    /* auto: the room's level; the owner's stands, and setting one ends auto */
    display_level(40); display_auto(1); lux = 0; bright_want = 1 + (30 * 132 + 50) / 100;
    check(until(bright, 2500) && display_level(-1) == 40 && display_auto(-1) == 1, "auto in the dark: the darkest level, 30, the owner's 40 kept");
    display_least(5); bright_want = 1 + (5 * 132 + 50) / 100; check(until(bright, 2500) && display_least(-1) == 5 && display_auto(-1) == 1, "a darkest level of the owner's: followed, auto stays");
    lux = 5000; bright_want = 133; check(until(bright, 2500), "auto in daylight: 100");
    lux = NAN; bright_want = 1 + (40 * 132 + 50) / 100; check(until(bright, 2500), "no reading: the owner's level");
    display_level(30); check(!display_auto(-1), "setting a level ends auto");

    display_shutdown(); check(dark(), "the end: dark");
    display_level(100); usleep(1300000); check(dark(), "and nothing drawn after it");
}

/* the brightness file cannot be written at first (a full device), then can: written again without another change */
static void later(void)
{
    led = "aw21036"; value = 0xa2; char b[200], g[200], e[80];
    snprintf(b, sizeof b, "%s", file(led, 1, "brightness")); snprintf(g, sizeof g, "%s", file(led, 1, "frame"));
    check(display_present(), "found");
    unlink(b); unlink(g); if (symlink("/dev/full", b) || symlink("/dev/full", g)) fails++;
    display_auto(0); display_timers(0); display_start(); display_show("8", 60, e, sizeof e);
    usleep(1500000);
    unlink(b); unlink(g); put(b, "77\n"); put(g, "\n");
    want("        ####", "        #  #", "        ####", "        #  #", "        ####");
    bright_want = 133; check(until(pic, 3000) && until(bright, 1000), "writes that failed are tried again");
}
static void nofile(void) { check(!display_present(), "a chip's file missing: no display of ours"); display_start(); }
static void none(void) { check(!display_present(), "no driver there: no display"); }
static void notable(void)
{
    led = "aw21036"; value = 111; char e[80];
    display_auto(0); display_timers(0); display_start(); display_show("8", 60, e, sizeof e);
    want("        ####", "        #  #", "        ####", "        #  #", "        ####");
    bright_want = 255; check(until(pic, 3000) && until(bright, 500), "no table: 111 a dot, brightness the plain scale");
}
/* the time as the face draws it, in a zone and out of another.  Read back by the digits' own table, two spellings of
 * the font (here from stock's LEDSegmentConfig.json: column * 5 + row of each lit dot) */
static int face_is(int h, int m, int lead)
{
    static const char *const seg[10] = { "0,1,2,3,4,5,9,10,14,15,16,17,18,19", "10,11,12,13,14", "0,2,3,4,5,7,9,10,12,14,15,16,17,19",
        "0,2,4,5,7,9,10,12,14,15,16,17,18,19", "0,1,2,7,12,15,16,17,18,19", "0,1,2,4,5,7,9,10,12,14,15,17,18,19", "0,1,2,3,4,7,9,12,14,17,18,19",
        "0,5,10,15,16,17,18,19", "0,1,2,3,4,5,7,9,10,12,14,15,16,17,18,19", "0,1,2,5,7,10,12,15,16,17,18,19" };
    int d[4] = { h >= 10 || lead ? h / 10 : -1, h % 10, m / 10, m % 10 }, x[4];
    #define WIDE(n) ((n) == 1 ? 3 : 4)
    x[1] = 9 - WIDE(d[1]); x[0] = d[0] < 0 ? 0 : x[1] - 1 - WIDE(d[0]); x[2] = 12; x[3] = 13 + WIDE(d[2]);
    for (int r = 0; r < 5; r++) memset(want_pic[r], ' ', 21);
    want_pic[1][10] = want_pic[3][10] = '#';
    for (int i = 0; i < 4; i++) for (const char *p = d[i] < 0 ? "" : seg[d[i]]; *p; p += strspn(p, ",")) { int n = (int)strtol(p, (char **)&p, 10); want_pic[n % 5][x[i] + n / 5] = '#'; }
    return pic();
}
static int twelve;
static int face_now(void);
static int face_dot(void) { return face_now() && dot(0, 21) == 1 && !dot(4, 21); }
static int face_now(void)
{
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    return twelve ? face_is(tm.tm_hour % 12 ? tm.tm_hour % 12 : 12, tm.tm_min, 0) : face_is(tm.tm_hour, tm.tm_min, 1);
}
/* TZ to the zone in which it is H o'clock now */
static void hour(int h)
{
    time_t t = time(NULL); struct tm u; gmtime_r(&t, &u); char z[20];
    snprintf(z, sizeof z, "AAA%d", (u.tm_hour - h + 36) % 24 - 12); setenv("TZ", z, 1); tzset();
}
static void clockface(void)
{
    led = "aw21036"; value = 0xa2; hour(8);
    display_auto(0); display_timers(1); display_start();
    check(until(face_now, 3000) && !dot(0, 21) && !dot(4, 21), "24-hour face: 08 with its 0, no dot at the right");
    /* a zone that arrives while it runs (on an Echo bionic's tzset reads root's property; here TZ) */
    hour(21); check(until(face_now, 3000), "a time zone that arrives later: taken without a restart");
    twelve = 1; display_12h(1); check(until(face_now, 3000) && !dot(0, 21) && !dot(4, 21), "12-hour face: 9, no 0, no dot");
    hour(0); check(until(face_now, 3000), "12-hour face: 12 at midnight");
    pthread_mutex_lock(&core_lock); running = 1; left = 7200000; pthread_mutex_unlock(&core_lock);
    /* the dot waited for (the face is there before it), and both there still later.  Waited for that time too: display.c
     * looks once a second, so a look right after the minute changed finds the last one's face (CI, 2026-12-30) */
    check(until(face_dot, 3000) && (usleep(1500000), until(face_dot, 1500)), "a timer of two hours: the time, and the dot");
    pthread_mutex_lock(&core_lock); running = 0; pthread_mutex_unlock(&core_lock);
    /* nobody set the clock: dashes; the time as soon as it is set */
    synced = 0; want("", "          #", "#### ####   #### ####", "          #", "");
    check(until(pic, 2500) && !dot(0, 21) && !dot(4, 21), "the clock not set yet: dashes, no time");
    zoned = 0; synced = 1; usleep(2200000); check(pic(), "the clock set, no zone yet: dashes still");
    zoned = 1; check(until(face_now, 3000), "both set: the time");
}

static void texts(void)
{
    char e[80];
    led = "aw21036"; value = 0xa2;
    tfont_copy();
    check(!tfont_load(), "the glyph map of the fake Echos folder loads");
    display_auto(0); display_timers(0);
    display_start();
    check(until(settled, 3000) && !dark(), "the face is drawn first");

    /* free text, centred, as the font lays it out */
    const char *hi = "Hi \xc3\xa4";
    check(!display_text_show(hi, 3, 0), "a UTF-8 text is taken");
    check(wait_canvas(hi, 0, 0, 3000), "Hi ä (UTF-8) drawn centred, dot for dot");
    check(wait_away(hi, 0, 4500), "after its 3 s the face is back");

    /* manual text is never uppercased; auto-generated text with the setting on is */
    display_uppercase(0);
    check(!display_text_show("abc", 3, 1) && wait_canvas("abc", 0, 0, 2500), "uppercase off: generated text stays as it is");
    display_uppercase(1);
    check(!display_text_show("abc", 3, 1) && wait_canvas("ABC", 0, 0, 2500), "uppercase on: generated text in capitals");
    check(!display_text_show("abc", 3, 0) && wait_canvas("abc", 0, 0, 2500), "manual text (uppercase 0) is never uppercased");
    check(display_uppercase(-1) == 1, "the setting reads back");

    /* refused: not UTF-8, too long, negative timeout; nothing shown changes */
    check(display_text_show("\xff\xfe", 3, 0) == -1 && display_text_show("\xe2\x98", 3, 0) == -1, "invalid UTF-8 refused");
    { char big[300]; memset(big, 'a', 256); big[256] = 0; check(display_text_show(big, 3, 0) == -1, "over 255 bytes refused"); }
    check(display_text_show("ok", -1, 0) == -1 && display_text_show("ok", 301, 0) == -1, "timeouts out of range refused");
    check(wait_canvas("abc", 0, 0, 1000), "a refused text leaves the one shown");

    /* timeout 0: the width gives the time (3 s when it fits) */
    check(!display_text_show("ab", 0, 0) && wait_canvas("ab", 0, 0, 1000), "timeout 0: shown");
    usleep(1800000); check(settled() && canvas_is("ab", 0, 0), "timeout 0: still there after 1.8 s");
    check(wait_away("ab", 0, 4500), "timeout 0: gone after its 3 s (the face back)");

    /* 21.6°C is 23 columns with the stock spacing: it scrolls rather than squeezing glyphs together */
    check(!display_text_show("21.6\xc2\xb0" "C", 2, 0) && wait_scroll("21.6\xc2\xb0" "C", 0, 1500),
          "21.6°C keeps its glyph gaps and scrolls");
    check(wait_away("21.6\xc2\xb0" "C", 0, 3000), "after its 2 s the face is back");

    /* the scroll speed is a setting (1..20 columns a second, default 6), clamped */
    check(display_scroll_speed(-1) == DISPLAY_SCROLL_DEFAULT, "scroll speed default: %d columns/s", display_scroll_speed(-1));
    display_scroll_speed(0); check(display_scroll_speed(-1) == DISPLAY_SCROLL_MIN, "scroll speed 0 clamped to the minimum");
    display_scroll_speed(99); check(display_scroll_speed(-1) == DISPLAY_SCROLL_MAX, "scroll speed 99 clamped to the maximum");
    display_scroll_speed(DISPLAY_SCROLL_DEFAULT);

    /* a long text scrolls: the picture moves left, then the face returns when its time is up */
    const char *long_text = "This title does not fit the matrix at all";
    check(!display_text_show(long_text, 5, 0) && wait_scroll(long_text, 0, 2500), "a long text scrolls");
    unsigned char first[5][21];
    for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) first[r][c] = (unsigned char)(dot(r, c) != 0);
    usleep(450000);
    check(wait_scroll(long_text, 0, 2000), "still a marquee frame after 450 ms");
    int moved = 0; for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) if ((first[r][c] != 0) != (dot(r, c) != 0)) moved = 1;
    check(moved, "the marquee moved");
    check(wait_away(long_text, 0, 6500), "after its 5 s the face is back");

    /* an empty text clears what was shown */
    check(!display_text_show("AB", 30, 0) && wait_canvas("AB", 0, 0, 1000), "a text shown for 30 s");
    check(!display_text_show("", 1, 0) && wait_away("AB", 0, 1500), "an empty text takes it away at once");

    /* priorities: timers over the text; clock_show's hold over the text; both give the text back */
    display_timers(1);
    check(!display_text_show("HI", 30, 0) && wait_canvas("HI", 0, 0, 1000), "text for the priority checks");
    pthread_mutex_lock(&core_lock); running = 1; left = 64500; pthread_mutex_unlock(&core_lock);
    { int gone = 0; for (int i = 0; i < 80 && !gone; i++) { usleep(20000); gone = settled() && !canvas_is("HI", 0, 0); } check(gone, "a running timer takes over the text"); }
    pthread_mutex_lock(&core_lock); left = 3600000; pthread_mutex_unlock(&core_lock);
    check(wait_canvas("HI", 0, 0, 2500), "an hour and more left: the text again (the dot stays)");
    pthread_mutex_lock(&core_lock); running = 0; pthread_mutex_unlock(&core_lock);
    check(!display_show("8", 2, e, sizeof e) && wait_canvas("8", 0, 0, 1000), "clock_show's hold over the text");
    check(wait_canvas("HI", 0, 0, 3500), "after the hold: the text returns");

    /* the display off hides all of it; on again shows the text still valid */
    display_on(0); check(until(dark, 1500), "off: dark");
    display_on(1); check(wait_canvas("HI", 0, 0, 2500), "on again: the text");

    /* shutdown: dark, and another text is not drawn after it */
    display_shutdown(); check(dark(), "shutdown: dark");
    display_text_show("ZZ", 5, 0); usleep(500000); check(dark(), "nothing drawn after the shutdown");
    display_font_free(&tfont);
}

static void music(void)
{
    char e[80]; const char *pause = "\xe2\x8f\xb8";
    led = "aw21036"; value = 0xa2;
    tfont_copy();
    check(!tfont_load(), "music: the glyph map loads");
    display_auto(0); display_timers(0);
    display_start();
    check(until(settled, 3000) && !dark(), "music: the face first");

    /* a short title fits and is centred; generated text is in capitals while the setting is on */
    display_uppercase(1);
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 1);
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "c") == 0 && wait_canvas("A - C", 0, 0, 2500),
          "Sendspin: Artist - Title in capitals, centred");
    display_uppercase(0);
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "c") == 0 && wait_canvas("a - c", 0, 0, 2500),
          "uppercase off: as the player wrote it");
    display_uppercase(1);
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "", "solo") == 0 && wait_canvas("SOLO", 0, 0, 2500), "no artist: the title alone");
    /* ported regression checks on the new renderer: German capitals and the 255-byte edge, with the
     * caller's buffer checks for the two bytes over and the ß expansion (255 bytes accepted, 256 refused) */
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, NULL, "\xc3\x9f") == 0 && wait_canvas("SS", 0, 0, 2500),
          "Sendspin title: ß becomes SS in capitals");
    { char big[260]; memset(big, 'a', 255); big[255] = 0;
      check(display_music_title(DISPLAY_MUSIC_SENDSPIN, NULL, big) == 0, "a 255-byte title is taken");
      check(display_music_title(DISPLAY_MUSIC_SENDSPIN, NULL, "x") == 0 && wait_canvas("X", 0, 0, 2000), "a title replaces it");
      memset(big, 'a', 256); big[256] = 0;
      check(display_music_title(DISPLAY_MUSIC_SENDSPIN, NULL, big) == -1 && wait_away("X", 0, 2000),
            "a 256-byte title is refused and clears the old title");
      memset(big, 'a', 252); big[252] = 0xc3; big[253] = 0x9f; big[254] = 0xc3; big[255] = 0x9f; big[256] = 0;
      check(display_music_title(DISPLAY_MUSIC_SENDSPIN, NULL, big) == -1, "256 bytes with two ß is refused too"); }
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, NULL, "\xe2\x98") == -1, "truncated UTF-8 title refused");

    /* one pass, then the face while the music still plays; a new title shows again */
    display_scroll_speed(20);
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "", "SONG TITLE") == 0 && wait_scroll("SONG TITLE", 0, 2000),
          "a scrolling title shows");
    check(wait_away("SONG TITLE", 0, 4000), "after one pass the face is back (music still playing)");
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "", "NEW SONG") == 0 && wait_scroll("NEW SONG", 0, 2000),
          "a new title shows again");
    display_scroll_speed(DISPLAY_SCROLL_DEFAULT);
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "c") == 0 && wait_canvas("A - C", 0, 0, 2000), "short title back");
    check(wait_away("A - C", 0, 4000), "a short title shows for 3 s, then the face");

    /* a long title scrolls, changing columns over time */
    const char *long_t = "THE LONG ARTIST - A TITLE THAT WILL NOT FIT THE MATRIX";
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "the long artist", "a title that will not fit the matrix") == 0
          && wait_scroll(long_t, 0, 2500), "a long title scrolls");
    unsigned char first[5][21];
    for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) first[r][c] = (unsigned char)(dot(r, c) != 0);
    usleep(450000);
    check(wait_scroll(long_t, 0, 2000), "still scrolling after 450 ms");
    int moved = 0; for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) if ((first[r][c] != 0) != (dot(r, c) != 0)) moved = 1;
    check(moved, "the title moved");

    /* an empty title, a title too long and one not UTF-8 all clear the source's title, never stale */
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "", "") == 0 && wait_away(long_t, 0, 2500), "an empty title clears it");
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "c") == 0 && wait_canvas("A - C", 0, 0, 2000), "title back");
    { char big[300]; memset(big, 'a', 260); big[260] = 0;
      check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "", big) == -1 && wait_away("A - C", 0, 2500), "over 255 bytes refused, the old title gone"); }
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "c") == 0 && wait_canvas("A - C", 0, 0, 2000), "title back again");
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "", "\xff\xfe") == -1 && wait_away("A - C", 0, 2500), "not UTF-8 refused, the old title gone");

    /* a source switch clears the other's title at once: no stale title */
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "o", "x") == 0 && wait_canvas("O - X", 0, 0, 2000), "Sendspin playing");
    display_music_playing(DISPLAY_MUSIC_A2DP, 1);
    check(wait_away("O - X", 0, 2500), "A2DP starts: Sendspin's title gone at once");
    check(display_music_title(DISPLAY_MUSIC_A2DP, "p", "x") == 0 && wait_canvas("P - X", 0, 0, 2000), "A2DP's title shows");
    /* a late title from the source that is not playing is ignored (no stale title after a switch) */
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "z", "y") == -1, "a title of the inactive source is refused");
    usleep(300000);
    check(settled() && canvas_is("P - X", 0, 0), "the active source's title is still the one shown");
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 1);
    check(wait_away("P - X", 0, 2500), "Sendspin starts: A2DP's title gone at once");
    check(display_music_title(DISPLAY_MUSIC_A2DP, "q", "r") == -1, "A2DP's late title while Sendspin plays is refused");
    usleep(300000);
    check(settled() && !canvas_is("Q - R", 0, 0), "and does not appear");
    display_music_title(DISPLAY_MUSIC_SENDSPIN, "n", "x");
    check(wait_canvas("N - X", 0, 0, 2000), "Sendspin's new title shows");
    /* the old source reporting a stop does not touch the active one */
    display_music_playing(DISPLAY_MUSIC_A2DP, 0);
    usleep(300000);
    check(settled() && canvas_is("N - X", 0, 0), "the other source's stop leaves the playing title alone");

    /* pause/stop: the pause mark for two seconds, then the face */
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 0);
    check(wait_canvas(pause, 0, 0, 2500), "stopped: the pause mark");
    check(wait_away(pause, 0, 3800), "after two seconds the face is back");
    /* pause interrupted by play at once */
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 1);
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "c") == 0 && wait_canvas("A - C", 0, 0, 2000), "title shown");
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 0);
    check(wait_canvas(pause, 0, 0, 2500), "pause mark");
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 1);
    check(wait_away(pause, 0, 1500) && wait_away("A - C", 0, 1500), "played again within the two seconds: pause mark gone and the old title cleared");
    display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "c");

    /* timers over music, clock_show's hold over music; both give the title back */
    display_timers(1);
    pthread_mutex_lock(&core_lock); running = 1; left = 64500; pthread_mutex_unlock(&core_lock);
    { int gone = 0; for (int i = 0; i < 80 && !gone; i++) { usleep(20000); gone = settled() && !canvas_is("A - C", 0, 0); } check(gone, "a running timer over the title"); }
    pthread_mutex_lock(&core_lock); left = 3600000; pthread_mutex_unlock(&core_lock);
    check(wait_canvas("A - C", 0, 0, 2500), "an hour left: the title again (the dot stays)");
    pthread_mutex_lock(&core_lock); running = 0; pthread_mutex_unlock(&core_lock);
    display_timers(0);
    check(!display_show("8", 2, e, sizeof e) && wait_canvas("8", 0, 0, 1500), "clock_show's hold over the title");
    check(wait_canvas("A - C", 0, 0, 3500), "after the hold: the title returns");

    /* display off hides the title; on shows it still valid */
    display_on(0); check(until(dark, 1500), "off: dark");
    display_on(1); check(wait_canvas("A - C", 0, 0, 2500), "on again: the title");
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 0);
    display_font_free(&tfont);
}

static void volume(void)
{
    char e[80];
    led = "aw21036"; value = 0xa2;
    tfont_copy();
    check(!tfont_load(), "volume: the glyph map loads");
    display_auto(0); display_timers(0);
    display_start();
    check(until(settled, 3000) && !dark(), "volume: the face first");

    /* a change shows the level, centred; after 3 s the face returns */
    display_volume(42);
    check(wait_canvas("42", 0, 0, 2500), "volume 42 shown");
    check(wait_away("42", 0, 4500), "after 3 s the face is back");
    /* a second change replaces the number and starts the 3 s again */
    display_volume(42); check(wait_canvas("42", 0, 0, 2000), "42 again");
    usleep(2000000); display_volume(73);
    check(wait_canvas("73", 0, 0, 2500), "73 replaces the number");
    usleep(2000000); check(settled() && canvas_is("73", 0, 0), "still 73 two seconds after the last change");
    check(wait_away("73", 0, 3000), "gone 3 s after the last change");

    /* a text below returns after the volume's 3 s */
    check(!display_text_show("HI", 30, 0) && wait_canvas("HI", 0, 0, 2000), "a text under the volume");
    display_volume(55);
    check(wait_canvas("55", 0, 0, 2500), "volume over the text");
    check(wait_canvas("HI", 0, 0, 4500), "after 3 s the text returns");
    /* music below returns too */
    check(!display_text_show("", 1, 0) && wait_away("HI", 0, 1500), "the text cleared");
    display_uppercase(0);
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 1);
    check(display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "c") == 0 && wait_canvas("a - c", 0, 0, 2000), "music under the volume");
    display_volume(64);
    check(wait_canvas("64", 0, 0, 2500), "volume over the music");
    check(wait_canvas("a - c", 0, 0, 4500), "after 3 s the music title returns");
    display_music_playing(DISPLAY_MUSIC_SENDSPIN, 0);
    wait_away("a - c", 0, 2500);
    display_uppercase(1);

    /* timers stay above the volume: a running timer is not displaced by a volume change */
    display_timers(1);
    pthread_mutex_lock(&core_lock); running = 1; left = 64500; pthread_mutex_unlock(&core_lock);
    display_volume(88);
    usleep(900000);
    check(settled() && !canvas_is("88", 0, 0), "a running timer stays above the volume");
    pthread_mutex_lock(&core_lock); running = 0; pthread_mutex_unlock(&core_lock);
    display_timers(0);
    wait_away("88", 0, 1500);

    /* out-of-range levels and a display that is off: nothing drawn; on again the face */
    display_on(0); check(until(dark, 1500), "off: dark");
    display_volume(50); usleep(400000); check(dark(), "volume change while off: still dark");
    display_on(1); check(until(settled, 2000) && wait_away("50", 0, 4500), "on again, the old level over");
    display_volume(-1); display_volume(101); usleep(600000);
    check(settled() && canvas_is("50", 0, 0) == 0 && canvas_is("101", 0, 0) == 0, "out-of-range levels ignored");
    display_font_free(&tfont);
}

static void assist(void)
{
    char e[80]; const char *fact = "\xe2\x98\x80 12\xc2\xb0" "C";      /* ☀ 12°C */
    led = "aw21036"; value = 0xa2;
    tfont_copy();
    check(!tfont_load(), "assist: the glyph map loads");
    display_auto(0); display_timers(0);
    display_start();
    check(until(settled, 3000) && !dark(), "assist: the face first");

    /* assist_reply_render through display.c (the extraction is assistreply_test.c's): the fact shows and clears */
    check(assist_reply_render("Die Temperatur betr\xc3\xa4gt 21 Grad.", NULL) == 1 && wait_canvas("21\xc2\xb0" "C", 0, 0, 2500),
          "assist_reply_render: 21°C through display.c");
    display_assist_clear();
    check(wait_away("21\xc2\xb0" "C", 0, 2500), "assist_reply_render fact cleared");
    check(assist_reply_render("Ich habe das Licht eingeschaltet.", NULL) == 0, "assist_reply_render: no fact shows nothing");
    check(assist_reply_render("Zwischen 3 und 12 Grad, sonnig.", NULL) == 1 && wait_scroll("\xe2\x98\x80 \xe2\x86\x91" "12\xc2\xb0" "C \xe2\x86\x93" "3\xc2\xb0" "C", 0, 2500),
          "assist_reply_render: sunny high and low through display.c");
    display_assist_clear();
    check(wait_away("\xe2\x98\x80 \xe2\x86\x91" "12\xc2\xb0" "C \xe2\x86\x93" "3\xc2\xb0" "C", 0, 2500), "pair cleared");

    /* the reply's fact: 45% fits centred, the symbol with its temperature scrolls with normal glyph gaps */
    check(display_assist_show("45%", 3) == 0 && wait_canvas("45%", 0, 0, 2500), "assist: 45% drawn centred");
    check(display_assist_show(fact, 3) == 0 && wait_scroll(fact, 0, 2500), "assist: ☀ 12°C scrolls");
    /* held until cleared (-1): stays past a timeout's time, scrolls on */
    check(display_assist_show(fact, -1) == 0 && wait_scroll(fact, 0, 2500), "assist: held ☀ 12°C shown");
    usleep(1500000);
    check(settled() && canvas_some_shift(fact, 0), "assist: held fact still shown after 1.5 s");
    display_assist_clear();
    check(wait_away(fact, 0, 2500), "assist: clear takes the held fact away");
    display_assist_clear();
    /* a timeout of its own returns to the face, and clear takes it away at once */
    check(display_assist_show("45%", 2) == 0 && wait_canvas("45%", 0, 0, 2500), "assist: 45% for 2 s");
    check(wait_away("45%", 0, 4000), "assist: gone after its 2 s");
    check(display_assist_show("45%", 30) == 0 && wait_canvas("45%", 0, 0, 2000), "assist: 45% for 30 s");
    display_assist_clear();
    check(wait_away("45%", 0, 2500), "assist: clear takes only its own fact away");

    /* a manual text replaced by a reply, or the reply by a manual text: clear touches only the reply's */
    check(!display_text_show("HI", 30, 0) && wait_canvas("HI", 0, 0, 2000), "manual text shown");
    check(display_assist_show("45%", 30) == 0 && wait_canvas("45%", 0, 0, 2000), "reply replaces the manual text");
    display_assist_clear(); check(wait_away("45%", 0, 2500), "cleared: nothing beneath returns");
    check(!display_text_show("HI", 30, 0) && wait_canvas("HI", 0, 0, 2000), "manual text again");
    check(display_assist_show("45%", 30) == 0 && wait_canvas("45%", 0, 0, 2000), "reply replaces it");
    check(!display_text_show("AB", 30, 0) && wait_canvas("AB", 0, 0, 2000), "a manual text replaces the reply");
    display_assist_clear(); usleep(400000);
    check(settled() && canvas_is("AB", 0, 0), "assist clear leaves a manual text alone");

    /* timers and clock_show's hold stay above the reply */
    display_timers(1);
    pthread_mutex_lock(&core_lock); running = 1; left = 64500; pthread_mutex_unlock(&core_lock);
    usleep(1000000);
    check(settled() && !canvas_is("AB", 0, 0), "assist: a running timer is above");
    pthread_mutex_lock(&core_lock); running = 0; pthread_mutex_unlock(&core_lock);
    display_timers(0);
    check(!display_show("8", 2, e, sizeof e) && wait_canvas("8", 0, 0, 1500), "assist: clock_show's hold is above");
    check(wait_canvas("AB", 0, 0, 3500), "assist: the text below returns after the hold");
    /* empty and invalid facts refused */
    check(display_assist_show("", 2) == -1 && display_assist_show("\xff", 2) == -1
          && display_assist_show("45%", -2) == -1, "assist: empty, invalid and timeout -2 refused");
    display_font_free(&tfont);
}

/* Thread safety: web, ESPHome, Assist, Sendspin and Bluetooth set texts and settings while the display thread draws;
 * the font loads under pthread_once even when the first callers race display_start; nothing crashes, the end is dark. */
static long long mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static volatile int hammer_done;
static void *hammer(void *arg)
{
    int id = (int)(intptr_t)arg;
    char e[80];
    while (!hammer_done) {
        if (id == 0) { display_text_show("Caf\xc3\xa9 \xe2\x98\x81", 2, 0); display_assist_show("45%", 1); }
        else if (id == 1) { display_music_playing(DISPLAY_MUSIC_SENDSPIN, 1); display_music_title(DISPLAY_MUSIC_SENDSPIN, "a", "b");
                            display_music_playing(DISPLAY_MUSIC_A2DP, 1); display_music_title(DISPLAY_MUSIC_A2DP, "c", "d"); }
        else if (id == 2) { display_volume(42 + (int)(mono_ms() % 10)); display_uppercase(id & 1); display_scroll_speed(1 + (int)(mono_ms() % 20)); }
        else { display_show(id & 1 ? "21\xc2\xb0" "C sun" : "cloud", 1, e, sizeof e); display_volume(7); }
        usleep(1500);
    }
    return NULL;
}

static void concurrent(void)
{
    led = "aw21036"; value = 0xa2;
    tfont_copy();
    pthread_t th[4];
    for (int i = 0; i < 4; i++) check(!pthread_create(&th[i], NULL, hammer, (void *)(intptr_t)i), "hammer thread started");
    display_auto(0); display_timers(1);
    display_start();
    usleep(1200000);
    hammer_done = 1;
    for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
    display_shutdown();
    check(dark(), "after concurrent texts, music, volume and settings: dark at the end");
    display_font_free(&tfont);
}

int main(void)
{
    struct display_duty d[DISPLAY_STEPS];
    snprintf(dir, sizeof dir, "/tmp/displayXXXXXX"); if (!mkdtemp(dir)) return 1;
    table();
    check(!display_table(js, jlen, "aw21036", 1, d) && d[0].frame == 0xa2 && d[0].bright == 1 && d[132].bright == 133 && d[132].global == 232, "table: the driver's, glacier");
    check(!display_table(js, jlen, "aw21036", 2, d) && d[5].frame == 0x62, "table: cloud");
    check(!display_table(js, jlen, "aw21036", -1, d) && d[5].frame == 0x62 && !display_table(js, jlen, "aw21036", 9, d) && d[5].frame == 0x62, "table: a colour not known: the dimmer");
    check(!display_table(js, jlen, "lp5036_led_class_frame", 1, d) && d[9].global == 255, "table: no global value there");
    check(display_table(js, jlen, "aw", 1, d) && display_table(js, jlen / 2, "aw21036", 1, d) && display_table("{}", 2, "aw21036", 1, d) && display_table("[1]", 3, "aw21036", 1, d), "table: not one refused");
    char *z = strstr(strstr(js, "aw21036"), "\"brightness\":9"); if (z) memcpy(z, "\"brightness\":0", 14);
    check(display_table(js, jlen, "aw21036", 1, d), "table: a value out of range refused");
    if (access("firmware/cheesecake/rootfs/system/etc/led_display_config.json", R_OK) == 0) {
        FILE *f = fopen("firmware/cheesecake/rootfs/system/etc/led_display_config.json", "r"); size_t n = fread(js, 1, sizeof js, f); fclose(f);
        for (int i = 0; board.display_chips[i].led; i++) {
            int rc = display_table(js, n, board.display_chips[i].table, 1, d);
            check(!rc && d[132].bright == 255 && d[132].global == 255 && d[132].frame >= 111 && d[132].frame < 255 && d[1].bright < d[132].bright, "stock's own table: %s", board.display_chips[i].led);
        }
    } else printf("skip stock's own table: no unpacked firmware here\n");
    /* stock's steps of 132 (displayd's formula, slider 50): 16 at 10 lux, 53 at 50, 69 at 100, 95 at 300, 132 from 1460 */
    check(display_auto_level(10, -1, 1) == 12 && display_auto_level(50, -1, 1) == 41 && display_auto_level(100, -1, 1) == 53 && display_auto_level(300, -1, 1) == 72
          && display_auto_level(1470, -1, 1) == 100 && display_auto_level(90000, 50, 1) == 100, "auto: stock's curve");
    check(display_auto_level(0, -1, 30) == 30 && display_auto_level(5, -1, 1) == 1 && display_auto_level(-1, -1, 30) == 30 && display_auto_level(10, 32, 30) == 30
          && display_auto_level(0, 20, 21) == 21 && display_auto_level(2000, 100, 100) == 100 && display_auto_level(0, -1, 100) == 100, "auto: never under the darkest level, and down to it");
    int l = display_auto_level(100, -1, 30); check(display_auto_level(105, l, 30) == l && display_auto_level(130, l, 30) > l + 2 && display_auto_level(80, l, 30) < l - 2 && display_auto_level(1500, 99, 30) == 100, "auto: moved by 3 points or more");
    int bad = 0; for (float x = 0; x < 2000; x++) if (display_auto_level(x + 1, -1, 30) < display_auto_level(x, -1, 30)) bad = 1;
    check(!bad, "auto: never dimmer in more light");

    fflush(stdout);
    echo(lp, "lp5036", NULL, NULL);
    echo(is31, "is31fl3246", "device/global_current", NULL);
    echo(aw, "aw21036", "device/whitebalance", NULL);
    echo(later, "aw21036", "device/whitebalance", NULL);
    echo(nofile, "aw21036", "device/whitebalance", "aw21036:frame_2/brightness");
    echo(none, NULL, NULL, NULL);
    echo(notable, "aw21036", "device/whitebalance", "led_display_config.json");
    echo(clockface, "aw21036", "device/whitebalance", NULL);
    echo(texts, "aw21036", "device/whitebalance", NULL);
    echo(music, "aw21036", "device/whitebalance", NULL);
    echo(volume, "aw21036", "device/whitebalance", NULL);
    echo(assist, "aw21036", "device/whitebalance", NULL);
    echo(concurrent, "aw21036", "device/whitebalance", NULL);
    for (int st; wait(&st) > 0; ) fails += WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    char c[100]; snprintf(c, sizeof c, "rm -rf %s", dir); if (system(c)) fails++;
    printf("display_test: %s\n", fails ? "FAILED" : "all ok");
    return fails != 0;
}
