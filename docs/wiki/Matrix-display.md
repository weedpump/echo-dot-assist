# Matrix display

The **Echo Dot 5 with clock** (codenamed `cheesecake`) has a 5 × 21 dot matrix behind its clock. Hassmic draws it itself
(`display.c`): the clock, timers, brightness, music titles, volume changes, text from Home Assistant and, if you like,
what the Assist assistant answers. Amazon's own display service (DisplayD) is stopped once Hassmic has the LED files.
This fork pins Fire OS 6.5.7.5 / **8349**; the glyph map (`LEDSegmentConfig.json`, stock's plus fog and the ↑ ↓ arrows)
comes with the update and is mounted at every start (and used by Hassmic's own text renderer).

> [!TIP]
> **The short version.** On the Echo Dot 5 with clock, the matrix shows the clock when nothing else does. A music title
> scrolls across it once and then the clock returns; a timer counts down on it, a volume change shows the level for
> three seconds, and the **Lights** page has a **Clock display** card, a **Matrix display** card (uppercase, Assist
> replies, scroll speed) and a **Matrix text** card where you choose what it does. Text that fits is shown still, not
> scrolled; wider text keeps the stock font's spacing and scrolls. Assist replies show weather, high and low, a
> humidity or a battery level while the answer is spoken — and nothing at all when the answer states no such fact.
> The clock's own settings are in
> [Light ring](Light-ring.md#echo-dot-with-clock-the-clock-display).

- [Which Echos](#which-echos)
- [What shows on the matrix](#what-shows-on-the-matrix)
- [The Lights page](#the-lights-page)
- [Music titles](#music-titles)
- [Uppercase display text](#uppercase-display-text)
- [Assist replies](#assist-replies)
- [What a reply never shows](#what-a-reply-never-shows)
- [When something goes wrong](#when-something-goes-wrong)

## Which Echos

Only the Echo Dot 5 with clock. Every other supported Echo shows a light ring (the Echo Input one light) instead,
which is [Light ring](Light-ring.md). The display runs on Fire OS **8349** (Fire OS 6.5.7.5), the build this fork pins:
the update installs Hassmic's glyph map and the boot helper mounts it over the stock one, so the display keeps working
across updates. The Echo Dot 5 without the clock uses the ring like the other Dots.

## What shows on the matrix

Whichever Hassmic decides is most important; what shows for a while returns to what was there before.

| You see | When |
|---|---|
| a ringing timer, or a timer counting down | a timer rings (00:00 pulses) or has less than an hour left; the timers come first and are never pushed out for good (their dot at the top right says one runs) |
| what an automation sent with `clock_show` | the action's text while its hold lasts (a temperature with its unit, a weather icon, both) |
| a volume number | the volume changes (keys, page or Home Assistant), for three seconds |
| text you send | through the **Matrix text** card, Home Assistant's text entity or action, for **Display text timeout** seconds |
| what Assist answered | with **Show Assist replies** on, while the spoken reply plays, when the answer states a fact the display can show |
| a music title | Music Assistant plays here, or a phone plays over Bluetooth; `Artist - Title` scrolls one full pass (3 seconds when it fits), then the clock returns; the next track shows it again |
| `⏸` | music pauses or stops, for two seconds, then the clock returns |
| the clock | nothing else shows; 24- or 12-hour, or the temperature face taking turns with the last `clock_show` text (see [Light ring](Light-ring.md#echo-dot-with-clock-the-clock-display)) |

A text from **Matrix text** stays for **Display text timeout**; at 0 Hassmic judges its time from its width (3 seconds
when it fits, one full scroll through otherwise). Text that fits the 21 columns keeps still; wider text keeps the
stock font's one-column gaps between glyphs and scrolls. An Assist reply stays while the answer is spoken and returns
to the clock when its playback ends (a cancelled or failed request clears it at once). A music title shows one full
pass (or 3 seconds when it fits) and then the clock returns while the music plays on; a new track shows its title
again. While a timer, a `clock_show` hold or the volume hides a title, its time stands still and it finishes its
pass when it returns.

## The Lights page

The **Lights** page of the [settings page](Settings-page.md) has the cards for the clock model, beside the light
ring's. The clock, its brightness and 12-hour setting are in **Clock display** (and in Home Assistant as the clock's
entities; [Light ring](Light-ring.md#echo-dot-with-clock-the-clock-display)); the fork's two others:

| Card | What is in it |
|---|---|
| **Matrix display** | **Uppercase display text**, **Show Assist replies**, **Scroll speed** |
| **Matrix text** | A text box (up to 255 bytes of UTF-8) and its **Show text** button, and **Display text timeout** |

Text from the **Matrix text** card, the **Matrix text** entity in Home Assistant and the action `matrix_display_text`
all show the same way, for **Display text timeout** seconds. Text you type yourself is shown exactly as typed, capitals
or not; **Uppercase display text** applies to the titles Hassmic generates itself. Assist replies are not cut by that
timeout: they stay while the reply is played.

## Music titles

When Music Assistant plays on the Echo (a Sendspin player) or a phone plays over Bluetooth, the matrix shows
`Artist - Title` and scrolls it when it is longer than the display. The title changes with the track; pausing or
stopping replaces it with `⏸` for two seconds, then the clock returns. The title comes from the music server or from
the phone's own player (AVRCP), not from the audio itself, so a stream without metadata shows nothing.

The matrix is small: a title longer than the display scrolls across it once and then the clock returns, and a title
that fits is shown still for three seconds; a new track brings the title back. **Scroll speed** (1 to 20 columns per
second, 6 by default; also in Home Assistant) sets how fast long text and titles move, and changes apply at once.
Pausing or stopping replaces the title with `⏸` for two seconds; after that the clock returns. An empty title, one over
255 bytes or one that is not UTF-8 clears the source's title, and a source starting clears the other's, so no stale
title stays after a switch. Only what the font has is shown.

## Uppercase display text

The matrix font reads capitals better than lower case, so the text Hassmic generates itself — music titles from
Music Assistant and from a Bluetooth phone — is uppercased when **Uppercase display text** is on (the default). Text
you type in yourself, through the **Matrix text** card, Home Assistant's text entity or the action, stays exactly as you
wrote it.

The conversion is UTF-8 safe: German umlauts and the other Latin-1 letters the font has in capitals go up, ß becomes
"SS" (the font has no capital ß), and numbers, punctuation, the degree and percent signs, arrows and the weather
symbols pass through untouched.

## Assist replies

The **Show Assist replies** switch (on by default) puts what Home Assistant's Assist pipeline answers on the matrix when
the answer plainly states one of the display's facts. The reply text and the question you asked are both read, in German
and English:

| The answer states | The matrix shows |
|---|---|
| a temperature with the conditions | the weather symbol and the value, e.g. `☀ 12°C` |
| the day's high and low as a pair | both with arrows: `↑12°C ↓3°C` — "zwischen … und …" or "between … and …" |
| a humidity or a battery level | the percentage, e.g. `45%` |

The weather symbol follows the answer's own words: storm, snow, rain, wind, fog, partly cloudy, cloudy, sunny — in that
order, so "neblig und bewölkt" is fog and a rain chance is not rain. Fog has its own symbol (three staggered dotted
lines) that the update brings with the glyph map. A condition that is negated ("kein Regen", "no rain") sets no
symbol.

A bare percentage is read from the question: "45%" after "Wie ist der Akkustand?" is a battery level, and after "Wie
hoch ist die Luftfeuchtigkeit?" the humidity. A percentage the reply itself ties to rain, snow or a chance stays
refused.

A German decimal comma becomes a point on the matrix — "22,3 Grad" shows `22.3°C` — because the font has the point and
one mark reads the same in German and English. Digits keep their precision. Text you type yourself keeps its comma.

## What a reply never shows

The reading is deliberately conservative: an answer that states none of those facts shows nothing, and the clock stays.

- **One temperature per reply.** A reply that names several shows only the first the parser takes.
- **High and low only as the answer names them**: "zwischen … und …" or "between … and …" as a pair, or "high" and
  "low" beside the numbers — never as a Celsius/Fahrenheit mix.
- **Units stay with their numbers.** Fahrenheit is shown only where the number's own words say so ("68 Grad
  Fahrenheit", "68°F"); a value is never re-read as Fahrenheit because it looks high. A value outside −60 to 60 °C
  (−76 to 140 °F) is refused as weather.
- **Direction and angle words refuse a temperature.** "Windrichtung 45 Grad", "Kurs 45 Grad" or "Drehe das Bild um
  45 Grad" are not weather.
- **No words, no numbers.** Only digits, the degree sign, `%`, the point, the arrows and the font's symbols reach the
  display; a number from an unrelated reply never appears.
- **The font is finite.** A symbol the glyph map lacks cannot be shown; the reply text itself never appears, only the
  extracted fact.

If no fact shows, the reply is still spoken as usual — only the matrix stays on its clock.

## When something goes wrong

### The matrix stays dark

Check **Lights › Clock display** is on, then **Clock brightness** (or switch **Clock auto brightness** off to take a
fixed level). If the Echo was just updated, its stock displayd may start once; Hassmic stops it again; the log says
`clock display:` when Hassmic has the LED files. A matrix that stays dark after a restart while the ring and sound work
is worth a line in [Troubleshooting](Troubleshooting.md).

### A text does not appear

Text is limited to 255 bytes of UTF-8, and only glyphs the font has are shown (one the map lacks is tried as its upper
case, else shown as `?`). A text that is not shown at all usually means the display is off, the text is too long, or its
time was 0 and the text is empty. Try a short plain text and 15 seconds.

### An Assist reply shows nothing

That is usually right: the answer stated no weather fact, a humidity or a battery level. Weather answers work best when
they name the condition and the temperature in one sentence ("Heute ist es sonnig mit 12 Grad"). A reply about a timer,
a light or a recipe shows nothing by design. A reply that is cancelled or fails takes its fact away at once.

### Lowercase is hard to read

Switch **Uppercase display text** on (it is on by default). It uppercases music titles only; text you type stays as
you wrote it, so type it in capitals if you want capitals.

### Music title is missing

The title comes from the music server or the phone's own player. A stream without metadata, or a phone that sends none
over Bluetooth, shows nothing. A title that appears twice or late is the player's metadata, not the display.
