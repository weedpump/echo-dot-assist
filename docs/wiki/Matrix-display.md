# Matrix display

The Echo Dot 5 with clock (`cheesecake`) has a 5 × 21 dot matrix behind its clock. Besides the clock and timers,
Hassmic can show text you send from the settings page or Home Assistant, the artist/title of music from Music
Assistant (Sendspin) or a Bluetooth phone (AVRCP), and a few facts from an Assist answer. Hassmic's own renderer
(`display.c`) draws it.

- [What shows](#what-shows)
- [The Lights page](#the-lights-page)
- [Music titles](#music-titles)
- [Text](#text)
- [Assist replies](#assist-replies)
- [When something goes wrong](#when-something-goes-wrong)

## What shows

In order of precedence:

| You see | When |
|---|---|
| a ringing timer or countdown | a timer rings or has less than an hour left |
| `clock_show` text | while the action's hold lasts |
| text you send | for **Display text timeout** seconds (0: automatic) |
| an Assist reply's fact | while its spoken reply plays, when **Show Assist replies** is on |
| a music title | a track starts; `Artist - Title` scrolls one pass (3 seconds when it fits), then the clock returns |
| `⏸` | music pauses or stops, for two seconds |
| the clock | nothing else shows |

Text that fits the 21 columns is shown still; wider text keeps the stock font spacing and scrolls at **Scroll speed**.

## The Lights page

On the Lights page the **Clock display** card holds the existing clock settings; this feature adds:

| Card | Settings |
|---|---|
| **Matrix display** | **Uppercase music titles**, **Show Assist replies**, **Scroll speed** |
| **Matrix text** | a text box (up to 255 bytes of UTF-8), **Show text**, and **Display text timeout** |

The same options are in Home Assistant as `matrix_display_uppercase`, `matrix_display_assist_replies`,
`display_scroll_speed`, `display_text_timeout`, the text entity `matrix_display_text` and the action of the same
name. A timeout of 0 uses automatic timing. Text you type stays as written; **Uppercase music titles** (on by
default) uppercases artist and track names, with UTF-8-safe German umlauts and `ß → SS`.

## Music titles

Music Assistant (Sendspin) and phones over Bluetooth (AVRCP) show `Artist - Title`. A title shows one pass, then the
clock returns; a new track shows its title again. Pause or stop shows `⏸` for two seconds. Only the active source's
title is shown, so a late update from the other source never replaces it. A title that is empty, not UTF-8 or over
255 bytes clears it.

## Text

Text is limited to 255 bytes of valid UTF-8. Glyphs come from the Echo's stock `LEDSegmentConfig.json` plus a few
built-in symbols it lacks (such as `%`, arrows and pause); a missing glyph is tried as its uppercase form, else shown
as `?`. The signed web API
`POST /api/display/text` with `{"text":"…"}` and the Home Assistant text entity and action use the same path.

## Assist replies

**Show Assist replies** (on by default) shows what an Assist answer plainly states, in German or English:

| Answer states | Matrix shows |
|---|---|
| a temperature with conditions | weather symbol and value, e.g. `☀ 12°C` |
| a high/low pair ("zwischen … und …") | `↑12°C ↓3°C` |
| a humidity or battery level | `45%` |

A reply stays while it is spoken and is cleared when playback ends, is cancelled, fails, or **Show Assist replies**
is switched off. The parser is conservative: one temperature per reply, units stay with their number, Fahrenheit needs
an explicit word (or `°F`), direction or angle words are refused, negated conditions set no icon, a precipitation
chance is no weather condition, and a percentage needs its subject in the same sentence near the number. Decimal
commas in temperatures become points. Anything else shows nothing and the clock stays.

## When something goes wrong

### The matrix stays dark

Check **Clock display** is on and **Clock brightness** (or auto brightness) is set. The log says `clock display:` once
Hassmic has the LED files.

### A text does not appear

Text must be valid UTF-8 up to 255 bytes; check the display is on and the timeout is not 0 for an empty text.

### An Assist reply shows nothing

The answer likely stated no supported fact. Weather answers work best with condition and temperature in one sentence.

### Lowercase is hard to read

Keep **Uppercase music titles** on; manual text is always shown as typed.

### Music title is missing

A title appears only when the music server or phone supplies metadata; streams without metadata show nothing.
