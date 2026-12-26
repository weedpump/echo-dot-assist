/* displayd.c's uppercase for auto-generated text (the display_uppercase setting): ASCII and the Latin-1 lower case
 * letters devices/cheesecake/LEDSegmentConfig.json has an upper case glyph for go up, ß as "SS" and ÿ as Ÿ, ð ý þ and
 * everything beyond Latin-1 stay as they are, numbers, punctuation and the symbols survive, manual text through
 * displayd_render is never uppercased, and a setting that is off changes nothing.  The fake DisplayD log
 * (HASSMIC_FAKE_DISPLAYD_LOG) is read back and decoded to check the exact bytes. */
#include "displayd.h"
#include "board.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

const struct board board = { .displayd = 1 };          /* the test stands in for a Cheesecake */
int clock_zone_info(char *zone, size_t cap, const char **how, char cc[3][3]) { (void)zone; (void)cap; (void)how; (void)cc; return -1; }
static int upper_on = 1;
int settings_display_uppercase(void) { return upper_on; }

static char logpath[64];
static int fails;

static void fail(const char *what, const char *got, const char *want)
{
    fails++;
    printf("FAIL %s: got \"%s\" want \"%s\"\n", what, got, want);
}

/* The last render line's decoded text, or NULL when nothing was rendered. */
static char *last_render(void)
{
    FILE *f = fopen(logpath, "rb");
    if (!f) return NULL;
    char line[1024], *last = NULL;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "render ", 7)) { free(last); last = strdup(line); }   /* the newest line wins */
    fclose(f);
    if (!last) return NULL;
    char *p = strchr(last, ' ');
    p = strchr(p + 1, ' ');
    if (!p) { free(last); return NULL; }
    p++;
    p[strcspn(p, "\r\n")] = 0;
    size_t n = strlen(p);
    if (n % 2) { free(last); return NULL; }
    char *out = malloc(n / 2 + 1), *o = out;
    for (size_t i = 0; i < n; i += 2) {
        int hi = p[i] > '9' ? (p[i] & 15) + 9 : p[i] - '0';
        int lo = p[i + 1] > '9' ? (p[i + 1] & 15) + 9 : p[i + 1] - '0';
        *o++ = (char)(hi * 16 + lo);
    }
    *o = 0;
    free(last);
    return out;
}

static void render_is(const char *what, const char *artist, const char *title, const char *want)
{
    remove(logpath);
    if (displayd_media_title(artist, title) != 0) { fail(what, "(no render)", want); return; }
    char *got = last_render();
    if (!got) { fail(what, "(nothing rendered)", want); return; }
    if (strcmp(got, want)) fail(what, got, want);
    free(got);
}

int main(void)
{
    snprintf(logpath, sizeof logpath, "/tmp/displayd_test.%d.log", (int)getpid());
    setenv("HASSMIC_FAKE_DISPLAYD", "1", 1);
    setenv("HASSMIC_FAKE_DISPLAYD_LOG", logpath, 1);
    if (!displayd_start()) { printf("FAIL displayd_start\n"); return 1; }

    /* ASCII, with and without an artist */
    render_is("ascii", NULL, "hello world", "HELLO WORLD");
    render_is("artist", "daft punk", "get lucky", "DAFT PUNK - GET LUCKY");
    render_is("mixed case", NULL, "Ye - Hello", "YE - HELLO");

    /* German and the rest of Latin-1 with an upper case glyph in the font's map */
    render_is("umlaut", NULL, "gro\u00df", "GROSS");                 /* ß -> SS */
    render_is("umlauts", NULL, "\u00e4\u00f6\u00fc\u00e4\u00f6\u00fc", "\u00c4\u00d6\u00dc\u00c4\u00d6\u00dc");
    render_is("accented", NULL, "\u00e0\u00ef\u00f1\u00f8", "\u00c0\u00cf\u00d1\u00d8");   /* à ï ñ ø */
    render_is("y diaeresis", NULL, "\u00ff", "\u0178");               /* ÿ -> Ÿ */
    render_is("sharp s in word", NULL, "stra\u00dfe", "STRASSE");

    /* No upper case glyph for these in the font's map: they stay as they are */
    render_is("no glyph", NULL, "\u00f0\u00fd\u00fe", "\u00f0\u00fd\u00fe");            /* ð ý þ */
    render_is("latin ext", NULL, "\u0107\u0142", "\u0107\u0142");                        /* ć ł */

    /* Numbers, punctuation and symbols survive untouched */
    render_is("numbers", NULL, "45% -3\u00b0c", "45% -3\u00b0C");
    render_is("weather", NULL, "\u2600 12\u00b0c \u219112\u00b0c \u21933\u00b0c", "\u2600 12\u00b0C \u219112\u00b0C \u21933\u00b0C");
    render_is("dots", NULL, "a.b-c_d:e;f", "A.B-C_D:E;F");

    /* The setting off changes nothing */
    upper_on = 0;
    render_is("off", NULL, "hello w\u00f6rld", "hello w\u00f6rld");
    upper_on = 1;

    /* Manual text through displayd_render is never uppercased */
    remove(logpath);
    if (displayd_render("manual text 42", 0) != 0) fail("manual render", "(failed)", "ok");
    {
        char *got = last_render();
        if (!got || strcmp(got, "manual text 42")) fail("manual render", got ? got : "(nothing)", "manual text 42");
        free(got);
    }

    /* Empty titles render nothing at all */
    remove(logpath);
    if (displayd_media_title(NULL, "") != 0 || last_render()) fail("empty title", "(rendered)", "(nothing)");

    /* Too long for the buffer: refused, nothing rendered */
    {
        char big[300];
        memset(big, 'a', sizeof big - 1); big[sizeof big - 1] = 0;
        remove(logpath);
        if (displayd_media_title(NULL, big) != -1 || last_render()) fail("too long", "(rendered)", "(refused)");
    }

    /* The buffer's edge: a title of exactly 255 bytes still renders — the checks reserve the terminating NUL,
     * so the last byte goes to out[254] and out[255] terminates it */
    {
        char big[256], want[256];
        memset(big, 'a', 255); big[255] = 0;
        memset(want, 'A', 255); want[255] = 0;
        render_is("boundary 255", NULL, big, want);
    }
    /* Two bytes over that limit: refused by the caller's own length check.  (Uppercasing never
     * lengthens a title — ß becomes "SS", two bytes for two — so displayd_upper's own checks only
     * ever bind defensively, with room for the NUL in every branch) */
    {
        char big[260];
        memset(big, 'a', 252); big[252] = '\xc3'; big[253] = '\x9f';
        big[254] = '\xc3'; big[255] = '\x9f'; big[256] = 0;
        remove(logpath);
        if (displayd_media_title(NULL, big) != -1 || last_render()) fail("256-byte title", "(rendered)", "(refused)");
    }

    /* Invalid UTF-8 is copied as it stands and displayd_render's validation refuses it, as always */
    {
        char bad[8] = { (char)0xff, (char)0xfe, (char)0xfd, 0, 0, 0, 0, 0 };
        remove(logpath);
        if (displayd_media_title(NULL, bad) != -1) fail("invalid utf-8", "(accepted)", "(refused)");
    }
    {
        char trunc[4] = { (char)0xe2, (char)0x98, 0, 0 };               /* a two-byte sequence cut short */
        remove(logpath);
        if (displayd_media_title(NULL, trunc) != -1) fail("truncated utf-8", "(accepted)", "(refused)");
    }

    remove(logpath);
    if (fails) { printf("%d failures\n", fails); return 1; }
    printf("ok\n");
    return 0;
}