> [!IMPORTANT]
> **On the build after the switch to the daemon's own clock driver, this page describes the earlier DisplayD-based
> matrix build.** Hassmic now draws the clock display itself (`display.c`, the same driver upstream uses): the clock,
> timers, brightness, automatic brightness, 12-hour clock and the `clock_show` action are described in
> [Light ring](Light-ring.md#echo-dot-with-clock-the-clock-display). The **Matrix display** and **Matrix text** cards,
> the matrix text entity and action, the music titles, the uppercase option and the Assist replies on this page are
> kept in Hassmic and are being ported onto that driver; they are not active in this build. Existing values carry over:
> on and off, brightness, adaptive brightness and the 24-hour clock go to the clock's settings of the same name, the
> other settings stay saved.

# Matrix display

The **Echo Dot 5 with clock** (codenamed `cheesecake`) has a 5 × 21 dot matrix behind its clock. With this project's
firmware it shows the clock, a running timer, the volume and the current music title, and, if you like, what the Assist
assistant answers. This page is about that display. The port keeps Amazon's own display service, **DisplayD**, on Fire OS
6.5.7.5 / **8349**: the Echo's clock, its brightness and its animations stay Amazon's, and Hassmic only gives DisplayD
text to show.

> [!TIP]
> **The short version.** On the Echo Dot 5 with clock, the matrix shows the clock when nothing else does. Music titles
> scroll across it, a timer counts down on it, and the **Lights** page has a **Matrix display** card and a **Matrix
> text** card where you choose what it does. Assist replies show weather, high and low, a humidity or a battery level —
> and nothing at all when the answer states no such fact.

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
which is [Light ring](Light-ring.md). The display also needs the Echo's own firmware **8349** (Fire OS 6.5.7.5): the
update installs Hassmic's glyph map and the boot helper mounts it over DisplayD's, so the display keeps working across
updates. The Echo Dot 5 without the clock uses the ring like the other Dots.

## What shows on the matrix

Whichever DisplayD decides to show. A text or a reply takes the matrix until its time is up, then the clock returns.

| You see | When |
|---|---|
| the clock | nothing else shows; the format follows **24-hour clock** |
| a timer counting down | a timer runs; the one that ends first shows |
| a volume number | the volume changes, then the clock comes back after about three seconds |
| a music title | Music Assistant plays here, or a phone plays over Bluetooth; the title scrolls |
| `⏸` | music pauses or stops, for two seconds |
| text you send | through the **Matrix text** card, Home Assistant's text entity, or an automation |
| what Assist answered | with **Show Assist replies** on, when the answer states a fact the display can show |

The Echo's own screens — its clock, its animations — stay Amazon's. A text stays for **Display text timeout**; at
0 DisplayD decides how long the text needs from its width.

## The Lights page

The **Lights** page of the [settings page](Settings-page.md) has two cards for the clock model, beside the light
ring's:

| Card | What is in it |
|---|---|
| **Matrix display** | **Matrix display** (on/off), **Adaptive display brightness**, **Display brightness**, **24-hour clock**, **Uppercase display text**, **Show Assist replies** |
| **Matrix text** | A text box (up to 255 bytes of UTF-8) and its **Show text** button, and **Display text timeout** |

**Matrix display** switches the whole display on or off through DisplayD. **Adaptive display brightness** follows the
room on Amazon's own curve; **Display brightness** is the fixed level used while adaptive brightness is off. **24-hour
clock** shows the clock in 24-hour form instead of 12-hour.

Text from the **Matrix text** card, the **Matrix text** entity in Home Assistant and the action `matrix_display_text`
all show the same way, for **Display text timeout** seconds. Text you type yourself is shown exactly as typed, capitals
or not; **Uppercase display text** applies to the titles Hassmic generates itself.

## Music titles

When Music Assistant plays on the Echo (a Sendspin player) or a phone plays over Bluetooth, the matrix shows
`Artist - Title` and scrolls it when it is longer than the display. The title changes with the track; pausing or
stopping replaces it with `⏸` for two seconds, then the clock returns. The title comes from the music server or from
the phone's own player (AVRCP), not from the audio itself, so a stream without metadata shows nothing.

The matrix is small: a title longer than the display scrolls across it at DisplayD's own pacing, and the clock
returns when the render's time is over. A title is cut down to what fits one render, and only what the font has is
shown.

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

Check **Lights › Matrix display** is on, then **Display brightness** (or switch **Adaptive display brightness** off to
take a fixed level). If the Echo was just updated, its DisplayD restarts once; the log says `display-map` when the map
was mounted. A matrix that stays dark after a restart while the ring and sound work is worth a line in
[Troubleshooting](Troubleshooting.md).

### A text does not appear

Text is limited to 255 bytes of UTF-8, and only glyphs the stock font has are shown. A text that is not shown at all
usually means the display is off, the text is too long, or its time was 0 and DisplayD judged it too short. Try a short
plain text and 15 seconds.

### An Assist reply shows nothing

That is usually right: the answer stated no weather fact, a humidity or a battery level. Weather answers work best when
they name the condition and the temperature in one sentence ("Heute ist es sonnig mit 12 Grad"). A reply about a timer,
a light or a recipe shows nothing by design.

### Lowercase is hard to read

Switch **Uppercase display text** on (it is on by default). It uppercases music titles only; text you type stays as
you wrote it, so type it in capitals if you want capitals.

### Music title is missing

The title comes from the music server or the phone's own player. A stream without metadata, or a phone that sends none
over Bluetooth, shows nothing. A title that appears twice or late is the player's metadata, not the display.
