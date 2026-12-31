/* assistreply.c: the Assist reply's facts on the Cheesecake matrix display (the display_assist_replies
 * setting).  The extraction is held to the symbols stock's map plus displaytext.c's own additions have — temperatures with
 * their weather symbol, a day's high and low, a humidity or battery level, in German and English — and to being
 * conservative: a reply that does not plainly state one of those shows nothing, so a number from an unrelated
 * answer never reaches the display.  Rendering through display.c is checked in display_test.c's assist child. */
#include "assistreply.h"
#include <stdio.h>
#include <string.h>

int display_present(void) { return 0; }
int display_assist_show(const char *t, int s) { (void)t; (void)s; return -1; }

static int fails;

static void fail(const char *what, const char *got, const char *want)
{
    fails++;
    printf("FAIL %s: got \"%s\" want \"%s\"\n", what, got, want);
}

/* What the extraction says for a reply (and the question asked), or "(nothing)". */
static const char *extract(const char *reply, const char *question)
{
    static char out[64];
    out[0] = 0;
    if (!assist_reply_extract(reply, question, out, sizeof out)) return "(nothing)";
    return out;
}

static void want(const char *what, const char *reply, const char *question, const char *expected)
{
    const char *got = extract(reply, question);
    if (strcmp(got, expected)) fail(what, got, expected);
}

int main(void)
{
    /* --- the extraction: German --- */
    want("plain temperature", "Die Temperatur beträgt 21 Grad.", NULL, "21°C");
    want("negative", "Es werden -3 Grad.", NULL, "-3°C");
    want("sunny", "Heute ist es sonnig mit 12 Grad.", NULL, "\u2600 12°C");
    want("cloudy", "Bewölkt bei 7 Grad.", NULL, "\u2601 7°C");
    want("rain", "Regen und 8 Grad.", NULL, "\xf0\x9f\x8c\xa7 8°C");
    want("snow", "Schnee, -2 Grad.", NULL, "\xf0\x9f\x8c\xa8 -2°C");
    want("partly cloudy", "Teilweise bewölkt, 12 Grad.", NULL, "\xe2\x9b\x85 12°C");
    want("storm", "Gewitter bei 15 Grad.", NULL, "\xf0\x9f\x8c\xa9 15°C");
    want("wind", "Windig, 10 Grad.", NULL, "\xf0\x9f\x8c\xac 10°C");
    want("high and low by name", "Die Höchsttemperatur wird 12 Grad und die Tiefsttemperatur 3 Grad.", NULL,
         "\xe2\x86\x91" "12°C \xe2\x86\x93" "3°C");
    want("high and low, sunny", "Sonnig. Höchstwert 12 Grad, Tiefstwert 3 Grad.", NULL,
         "\u2600 \xe2\x86\x91" "12°C \xe2\x86\x93" "3°C");
    want("between", "Zwischen 3 und 12 Grad.", NULL, "\xe2\x86\x91" "12°C \xe2\x86\x93" "3°C");
    want("humidity", "Die Luftfeuchtigkeit beträgt 45 Prozent.", NULL, "45%");
    want("battery", "Der Akku ist bei 45 Prozent.", NULL, "45%");
    want("celsius spelled out", "Es sind 21 Grad Celsius.", NULL, "21°C");
    want("fahrenheit named", "Die Temperatur sind 75 Grade Fahrenheit.", NULL, "75°F");

    /* --- the extraction: English --- */
    want("en plain", "It is 21 degrees outside.", NULL, "21°C");
    want("en degree singular", "The temperature is 21 degree.", NULL, "21°C");
    want("en sunny high", "Sunny with a high of 12 degrees.", NULL, "\u2600 \xe2\x86\x91" "12°C");
    want("en high and low", "The high today is 12 degrees and the low is 3 degrees.", NULL,
         "\xe2\x86\x91" "12°C \xe2\x86\x93" "3°C");
    want("en between", "Between 3 and 12 degrees.", NULL, "\xe2\x86\x91" "12°C \xe2\x86\x93" "3°C");
    want("en humidity", "The humidity is 45 percent.", NULL, "45%");
    want("en battery", "The battery is at 45 percent.", NULL, "45%");
    want("en cloudy rain", "Cloudy with rain at 8 degrees.", NULL, "\xf0\x9f\x8c\xa7 8°C");

    /* --- the question decides what a bare percentage means --- */
    want("question battery", "45 Prozent.", "Wie ist der Akkustand?", "45%");
    want("question humidity", "45%.", "Wie hoch ist die Luftfeuchtigkeit?", "45%");
    want("question unrelated", "45 Prozent.", "Wann kommt der Bus?", "(nothing)");

    /* --- conservative: nothing the reply does not plainly state --- */
    want("no numbers", "Ich habe das Licht eingeschaltet.", NULL, "(nothing)");
    want("timer", "Der Timer ist gestellt.", NULL, "(nothing)");
    want("unrelated number", "Über 100 Menschen waren da.", NULL, "(nothing)");
    want("out of range", "Die Temperatur beträgt 120 Grad.", NULL, "(nothing)");
    want("rain chance only", "Es gibt 20 Prozent Regen.", NULL, "(nothing)");
    want("percent chance of rain en", "There is a 30 percent chance of rain.", NULL, "(nothing)");
    want("time not temperature", "Es ist zwischen 3 und 12 Uhr.", NULL, "(nothing)");
    want("empty reply", "", NULL, "(nothing)");
    want("number without unit", "Die Temperatur liegt bei 21.", NULL, "(nothing)");

    /* --- the review's regressions: the degree sign, decimals, signs, subjects and negations --- */
    want("degree sign C", "Die Temperatur ist 21°C.", NULL, "21°C");
    want("degree sign F", "Die Temperatur ist 75°F.", NULL, "75°F");
    want("decimal comma", "Es sind 19,5 Grad.", NULL, "19.5°C");
    want("decimal comma humidity", "Die Luftfeuchtigkeit beträgt 45,5 Prozent.", NULL, "45.5%");
    want("decimal point", "Es sind 19.5 Grad.", NULL, "19.5°C");
    want("spoken minus", "Es werden minus 3 Grad.", NULL, "-3°C");
    want("unicode minus", "Es werden \xe2\x88\x92" "3 Grad.", NULL, "-3°C");
    want("mixed units keep their own", "20 Grad Celsius und 68 Grad Fahrenheit.", NULL, "20°C");
    want("fahrenheit first", "68 Grad Fahrenheit und 20 Grad Celsius.", NULL, "68°F");
    want("between sorted by value", "Zwischen 12 und 3 Grad.", NULL, "\xe2\x86\x91" "12°C \xe2\x86\x93" "3°C");
    want("high and low without prefix", "Höchstwert 12 Grad, Tiefstwert 3 Grad.", NULL,
         "\xe2\x86\x91" "12°C \xe2\x86\x93" "3°C");
    want("percent subject near the number", "50 Prozent Regenwahrscheinlichkeit und 45 Prozent Luftfeuchtigkeit.", NULL, "45%");
    want("negated rain de", "Kein Regen, 8 Grad.", NULL, "8°C");
    want("negated rain en", "No rain, 8 degrees.", NULL, "8°C");
    want("wind direction refused", "Die Windrichtung ist 45 Grad.", NULL, "(nothing)");
    want("percent over 100", "Der Akku ist bei 150 Prozent.", NULL, "(nothing)");
    want("celsius bound", "Es sind 60 Grad.", NULL, "60°C");
    want("celsius over bound", "Es sind 61 Grad.", NULL, "(nothing)");
    want("fahrenheit bound", "Es sind 140 Grad Fahrenheit.", NULL, "140°F");
    want("fahrenheit over bound", "Es sind 141 Grad Fahrenheit.", NULL, "(nothing)");
    want("digits overflow", "123456789012345678901234567890 Grad.", NULL, "(nothing)");
    want("truncated UTF-8 beside", "\xe2\x88" " 21 Grad.", NULL, "21°C");

    /* --- the second review's regressions: signed and fractional values, unit ownership, angles --- */
    want("negative pair sorted", "Zwischen -8 und -2 Grad.", NULL,
         "\xe2\x86\x91" "-2°C \xe2\x86\x93" "-8°C");
    want("fractional pair sorted", "Zwischen 3,9 und 3,1 Grad.", NULL,
         "\xe2\x86\x91" "3.9°C \xe2\x86\x93" "3.1°C");
    want("negative percentage", "Akkustand -5 Prozent.", NULL, "(nothing)");
    want("fractional percentage over 100", "Luftfeuchtigkeit 100,9 Prozent.", NULL, "(nothing)");
    want("unit stays with its number", "20 Grad, 68 Grad Fahrenheit.", NULL, "20°C");
    want("mixed units are no pair", "Höchstwert 20°C, Tiefstwert 32°F.", NULL, "\xe2\x86\x91" "20°C");
    want("mixed units are no range", "Zwischen 20°C und 32°F.", NULL, "20°C");
    want("invalid celsius never fahrenheit", "Zwischen 70°C und 80°F.", NULL, "80°F");
    want("angle refused", "Drehe das Bild um 45 Grad.", NULL, "(nothing)");
    want("wind direction range refused", "Windrichtung zwischen 20 und 40 Grad.", NULL, "(nothing)");
    want("aus is no direction", "Die Temperatur aus dem Büro beträgt 21°C.", NULL, "21°C");
    want("humidity after a rain chance",
         "Die Regenwahrscheinlichkeit beträgt 40 Prozent und die Luftfeuchtigkeit 70 Prozent.", NULL, "70%");

    /* --- the hardware tests' regressions: one decimal mark on the display, fog with its own glyph --- */
    want("decimal comma becomes a point", "Es sind 22,3 Grad.", NULL, "22.3°C");
    want("decimal comma stays precise", "Die Luftfeuchtigkeit beträgt 45,75 Prozent.", NULL, "45.75%");
    want("fog", "Es ist neblig bei 5 Grad.", NULL, "\xf0\x9f\x8c\xab 5°C");
    want("fog noun", "Nebel, 4 Grad.", NULL, "\xf0\x9f\x8c\xab 4°C");
    want("fog formation", "Nebelbildung bei 3 Grad.", NULL, "\xf0\x9f\x8c\xab 3°C");
    want("hazy", "Dunstig bei 6 Grad.", NULL, "\xf0\x9f\x8c\xab 6°C");
    want("en foggy", "Foggy with 5 degrees.", NULL, "\xf0\x9f\x8c\xab 5°C");
    want("en misty", "It is misty at 7 degrees.", NULL, "\xf0\x9f\x8c\xab 7°C");
    want("fog before cloudy", "Neblig und bewölkt bei 5 Grad.", NULL, "\xf0\x9f\x8c\xab 5°C");
    want("negated fog de", "Kein Nebel, 8 Grad.", NULL, "8°C");
    want("negated fog en", "No fog, 8 degrees.", NULL, "8°C");

    /* --- the third review's regressions: wording, probabilities and sentence boundaries --- */
    want("post-number rotation", "Das sind 30 Grad Drehung.", NULL, "(nothing)");
    want("graduates is not Grad", "Das sind 15 graduates.", NULL, "(nothing)");
    want("sunny with rain probability de", "Morgen sonnig bei 12 Grad, Regenwahrscheinlichkeit 20 Prozent.", NULL,
         "\u2600 12\u00b0C");
    want("sunny with rain chance en", "Sunny with 12 degrees and a 20 percent chance of rain.", NULL,
         "\u2600 12\u00b0C");
    want("spaced degree F", "Die Temperatur betr\u00e4gt 12 \u00b0 F.", NULL, "12\u00b0F");
    want("old sentence's battery does not claim volume", "Der Akku ist voll. Die Lautst\u00e4rke betr\u00e4gt 50 Prozent.", NULL, "(nothing)");
    want("rain probability alone shows nothing", "Regenwahrscheinlichkeit 20 Prozent.", NULL, "(nothing)");
    want("rain probability after number shows nothing", "20 Prozent Regenwahrscheinlichkeit.", NULL, "(nothing)");
    want("chance of rain alone shows nothing", "There is a 20 percent chance of rain.", NULL, "(nothing)");
    want("old sentence's humidity does not claim another percentage", "Die Luftfeuchtigkeit ist hoch. Der Fortschritt betr\u00e4gt 50 Prozent.", NULL, "(nothing)");

    /* the fold's 1200 bytes: one byte less than the limit still shows, one more shows nothing */
    {
        char big[1400];
        const char *tail = " Die Temperatur beträgt 21 Grad.";
        size_t tl = strlen(tail);
        memset(big, 'a', sizeof big);
        memcpy(big + 1199 - tl, tail, tl); big[1199] = 0;
        want("fold boundary fits", big, NULL, "21°C");
        memcpy(big + 1200 - tl, tail, tl); big[1200] = 0;
        want("fold boundary over", big, NULL, "(nothing)");
    }
    {
        char probe[64];
        if (assist_reply_extract(NULL, NULL, probe, sizeof probe) != 0) fail("null reply", "(shown)", "(nothing)");
        probe[0] = 0;
        if (!assist_reply_extract("Die Temperatur ist 21 Grad.", NULL, probe, sizeof probe) || strcmp(probe, "21°C"))
            fail("null question", probe[0] ? probe : "(nothing)", "21°C");
    }

    if (fails) { printf("%d failures\n", fails); return 1; }
    printf("ok\n");
    return 0;
}