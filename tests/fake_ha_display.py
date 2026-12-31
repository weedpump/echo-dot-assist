#!/usr/bin/env python3
"""The clock display (display.c) with matrix text and Assist replies, as Home Assistant and the settings page have
it: the clock entities and clock_show, the matrix settings (uppercase, Assist replies, text timeout, scroll speed),
the free-text web and HA APIs (matrix_display_text entity and action), and Assist replies over
build/hassmic-host-clock with stand-ins of an AW21036's files and the independently created display_font.json glyph
map.  What is drawn is checked dot for dot against the fixture (tests/unit/displaytext_test.c holds the same rules on
the C side)."""
import asyncio, json, os, signal, subprocess, tempfile
os.environ.setdefault("HASSMIC_LOG_TOPICS", "all")
from aioesphomeapi import NumberInfo, SelectInfo, SwitchInfo, SwitchState, TextInfo, TextState, NumberState, VoiceAssistantEventType as Ev
from esphome_common import ROOT, check, home_assistant, port_open, run, sync, until
from webclient import req

PORT, HTTP_PORT, WEB, HTTPS_PORT, SELF_PORT = 16996, 16997, 28931, 16998, 16999

LEDS = tempfile.mkdtemp(prefix="hm-display-")
for _n in range(3):
    _d = f"{LEDS}/aw21036:frame_{_n}"; os.makedirs(_d + "/device")
    for _f, _t in (("frame", ""), ("brightness", "9"), ("device/whitebalance", "1 1 1")): open(f"{_d}/{_f}", "w").write(_t + "\n")
import shutil                                       # the test fixture map in the fake LED folder (HASSMIC_LED_ROOT)
shutil.copyfile(f"{ROOT}/tests/unit/display_font.json", f"{LEDS}/LEDSegmentConfig.json")

# ---- the glyph map and layout, as displaytext.c has them

def _own_glyphs():
    """Our own additional glyphs (same shapes as displaytext.c's own table); not part of the stock map."""
    table = {
        "%": (5, "##..#" "#..##" "..#.." ".#.##" "#..##"),
        "\u2191": (3, ".#." "###" ".#." ".#." ".#."),
        "\u2193": (3, ".#." ".#." ".#." "###" ".#."),
        "\u23f8": (5, "##.##" "##.##" "##.##" "##.##" "##.##"),
        "\U0001f32b": (7, ".#.#.#." "......." "#.#.#.#" "......." ".#.#.#."),
    }
    out = {}
    for ch, (w, rows) in table.items():
        cols = [0] * w
        for r in range(5):
            for c in range(w):
                if rows[r * w + c] == '#': cols[c] |= 1 << r
        out[ch] = (w, cols)
    return out
OWN = _own_glyphs()

def _load_font():
    chars = json.load(open(f"{ROOT}/tests/unit/display_font.json"))[0]["Characters"]
    font = {}
    for k, dots in chars.items():
        if len(k) != 1 or k in ("\ufe0e", "\ufe0f"): continue
        cols = [0] * max((i // 5 for i in dots), default=-1)
        cols = [0] * (len(cols) + 1) if dots else [0, 0]
        for i in dots: cols[i // 5] |= 1 << (i % 5)
        font[k] = (len(cols), cols)
    for k, v in OWN.items(): font.setdefault(k, v)
    return font


FONT = _load_font()

def _layout(text):
    glyphs = []
    width = 0
    for ch in text:
        if ch in ("\ufe0e", "\ufe0f"): continue
        g = FONT.get(ch) or FONT.get(ch.upper()) or FONT.get("?") or FONT.get(" ")
        if not g: continue
        if glyphs: width += 1
        glyphs.append((g, width)); width += g[0]
    return glyphs, width

def _draw(text, shift):
    glyphs, width = _layout(text)
    canvas = [["."] * 21 for _ in range(5)]
    centered = width <= 21
    if centered:
        x0 = (21 - width) // 2; pos = 0
    else:
        cycle = width + 4; pos = shift % cycle; x0 = 0
    for (w, cols), gx in glyphs:
        for copy in range(1 if centered else 2):
            cx0 = x0 + gx - pos + (0 if centered else copy * (width + 4))
            for c in range(w):
                cx = cx0 + c
                if cx < 0 or cx >= 21: continue
                for r in range(5):
                    if cols[c] >> r & 1: canvas[r][cx] = "#"
    return ["".join(row) for row in canvas]

def _expected(text):
    glyphs, width = _layout(text)
    if width <= 21: return [_draw(text, 0)]
    return [_draw(text, s) for s in range(width + 4)]

# ---- reading the LED files back
def _canvas():
    frames = [open(f"{LEDS}/aw21036:frame_{n}/frame").read().split("\n")[0] for n in range(3)]
    if any(len(f) != 72 for f in frames): return None
    canvas = [["."] * 21 for _ in range(5)]
    for r in range(5):
        for c in range(21):
            chain = c * 5 + r + 1                 # the left chip's channel 0 is wired to nothing
            chip, ch = divmod(chain, 36)
            v = int(frames[chip][ch * 2:ch * 2 + 2], 16)
            if v not in (0, 0x6f): return None    # a fade in flight
            if v: canvas[r][c] = "#"
    return ["".join(row) for row in canvas]

def _matches(text):
    c = _canvas()
    return c is not None and c in _expected(text)

async def wait_text(text, timeout=5.0):
    end = asyncio.get_running_loop().time() + timeout
    while asyncio.get_running_loop().time() < end:
        if _matches(text): return True
        await asyncio.sleep(0.03)
    return _matches(text)

async def wait_base(base, timeout=6.0):
    end = asyncio.get_running_loop().time() + timeout
    while asyncio.get_running_loop().time() < end:
        c = _canvas()
        if c == base: return True
        await asyncio.sleep(0.03)
    return _canvas() == base

async def main(e):
    ha = await home_assistant(e)
    c, by = ha.cli, ha.by
    # the clock's entities and this fork's three settings, no duplicates of the migrated ones
    for k in ("clock_display", "clock_brightness", "clock_face", "clock_timers", "clock_12h", "clock_auto_brightness"):
        check(k in by, f"clock entity {k} listed")
    check(isinstance(by.get("matrix_display_uppercase"), SwitchInfo) and isinstance(by.get("matrix_display_assist_replies"), SwitchInfo)
          and isinstance(by.get("display_text_timeout"), NumberInfo) and isinstance(by.get("display_scroll_speed"), NumberInfo)
          and (by["display_scroll_speed"].min_value, by["display_scroll_speed"].max_value) == (1, 20)
          and isinstance(by.get("matrix_display_text"), TextInfo) and by["matrix_display_text"].max_length == 255,
          "matrix_display_uppercase, matrix_display_assist_replies, display_text_timeout, display_scroll_speed, matrix_display_text listed")
    check(not any(k in by for k in ("matrix_display", "matrix_display_adaptive_brightness", "matrix_display_brightness", "matrix_display_24_hour_clock")),
          "the migrated matrix_display* entities are not duplicated beside the clock's")
    services = (await c.list_entities_services())[1]
    svc_txt = next((s for s in services if s.name == "matrix_display_text"), None)
    check(svc_txt is not None and [a.name for a in svc_txt.args] == ["text"] and any(s.name == "clock_show" for s in services),
          "actions: matrix_display_text and clock_show")
    await until(lambda: isinstance(ha.last(by["matrix_display_uppercase"].key, SwitchState), bool)
                and ha.last(by["matrix_display_assist_replies"].key, SwitchState) is not None
                and ha.last(by["display_scroll_speed"].key, NumberState) is not None)
    check(ha.last(by["matrix_display_uppercase"].key, SwitchState) is True and ha.last(by["matrix_display_assist_replies"].key, SwitchState) is True
          and ha.last(by["display_scroll_speed"].key, NumberState) == 6,
          "uppercase and Assist replies on, scroll speed 6 columns/s by default")

    # the face at rest (dashes: no time set), captured for "returns to what showed before" checks
    await asyncio.sleep(0.6)
    base = _canvas()
    check(base is not None and base != _draw("hi", 0), "the face is drawn at rest")

    # settings through the signed page: restored settings persist, and the text timeout is the one the APIs use
    b = e.page
    for name, value in (("display_text_timeout", 4), ("display_uppercase", "off"), ("display_assist_replies", "on"), ("display_scroll_speed", 9)):
        r = b.set(**{name: value})
        check(r.get("applied") == 1 and e.conf().get(name) == str(value), f"{name} saved through the signed page")
    await until(lambda: ha.last(by["display_scroll_speed"].key, NumberState) == 9)
    check(ha.last(by["display_scroll_speed"].key, NumberState) == 9, "scroll speed shown in Home Assistant")
    c.number_command(by["display_scroll_speed"].key, 12)
    await until(lambda: e.conf().get("display_scroll_speed") == "12" and ha.last(by["display_scroll_speed"].key, NumberState) == 12)
    check(e.conf().get("display_scroll_speed") == "12" and ha.last(by["display_scroll_speed"].key, NumberState) == 12,
          "scroll speed changed from Home Assistant")
    c.number_command(by["display_scroll_speed"].key, 99)
    await until(lambda: e.conf().get("display_scroll_speed") == "20")
    check(e.conf().get("display_scroll_speed") == "20", "scroll speed clamped to 20 from Home Assistant")

    # /api/display/text: UTF-8 with a symbol (the emoji presentation selector is dropped), and the configured timeout
    text = "Caf\xe9"
    body = json.dumps({"text": text}).encode()
    st, _, out = b.call("POST", "/api/display/text", body)
    res = json.loads(out)
    check(st == 200 and res == {"queued": True, "timeout": 4}, f"web API: queued with the timeout ({res})")
    check(await wait_text(text), "web API: Café drawn from the glyph map, centred")
    check(await wait_base(base, 6), "web API: after 4 s the face is back")
    # 21.6°C keeps the stock glyph gaps (23 columns > 21): it scrolls rather than being squeezed together
    body = json.dumps({"text": "21.6\u00b0C"}).encode()
    st, _, _ = b.call("POST", "/api/display/text", body)
    check(st == 200 and await wait_text("21.6\u00b0C"), "web API: 21.6°C shown with normal glyph spacing (scrolling)")
    await asyncio.sleep(0.6)
    check(_canvas() is not None, "21.6°C drawn")
    check(await wait_base(base, 6), "web API: 21.6°C returns to the face after its 4 s")
    body = json.dumps({"text": "Caf\xe9 \u2601\ufe0f"}).encode()
    st, _, _ = b.call("POST", "/api/display/text", body)
    check(st == 200 and await wait_text("Caf\xe9 \u2601"), "web API: the variation selector is skipped, the line scrolls")
    body = json.dumps({"text": "x" * 256}).encode()
    st, _, _ = req(WEB, "POST", "/api/display/text", body, b.headers("POST", "/api/display/text", body))
    check(st == 400, "web API: over 255 bytes refused")
    body = b'{"text":"before\\u0000after"}'
    st, _, _ = req(WEB, "POST", "/api/display/text", body, b.headers("POST", "/api/display/text", body))
    check(st == 400, "web API: embedded NUL refused")

    # Home Assistant's text entity and the action: manual text is never uppercased
    ent = by["matrix_display_text"]
    c.text_command(ent.key, "ok")
    check(await wait_text("ok"), "HA text entity: ok drawn as typed (lower case, uppercase setting off or on)")
    check(await until(lambda: any(isinstance(x, TextState) and x.key == ent.key and x.state == "ok" for x in ha.states)),
          "HA text entity reports the last submitted text")
    await c.execute_service(svc_txt, {"text": "Caf\xe9"})
    check(await wait_text("Caf\xe9"), "HA action matrix_display_text renders UTF-8")
    await sync(c)

    # Assist replies over the voice pipeline: weather with its symbol, fog with a normalised decimal, and nothing for
    # other replies; a reply stays while its answer plays (even past the text timeout), a cancelled run takes its fact
    # away at once; error shows nothing
    cli, va = ha.cli, ha.va
    await wait_base(base, 6)
    check(b.set(**{"display_text_timeout": 1}).get("applied") == 1, "text timeout 1 s for the Assist playback check")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_END, {"text": "Wie ist das Wetter?"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Heute ist es sonnig mit 12 Grad."})
    check(await wait_text("\u2600 12\xb0C", 4), "Assist reply: ☀ 12°C shown with normal glyph spacing")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_END, {"url": f"http://127.0.0.1:{HTTP_PORT}/long.wav?s=3"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_END, None)
    await sync(cli)
    await asyncio.sleep(1.4)
    check(await wait_text("\u2600 12\xb0C", 1), "Assist reply stays while its 3 s answer plays (past the 1 s text timeout)")
    check(await wait_base(base, 6), "when the reply's playback ends its fact returns to the face")

    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_END, {"text": "Wie ist das Wetter?"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Es ist neblig bei 5,5 Grad."})
    check(await wait_text("\U0001f32b 5.5\xb0C", 4), "Assist reply: fog glyph and the decimal point (5,5 -> 5.5)")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_END, {"url": f"http://127.0.0.1:{HTTP_PORT}/a.wav"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_END, None)
    await sync(cli)
    check(await wait_base(base, 5), "after the 0.5 s playback the fact returns to the face")

    # a failed run shows nothing
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_END, {"text": "Wie ist das Wetter?"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_ERROR, {"code": "tts-error", "text": "Etwas ist schiefgelaufen."})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_END, None)
    await sync(cli)
    await asyncio.sleep(0.6)
    check(_canvas() == base, "a failed run shows nothing")

    # the setting off: a reply shows nothing
    b.set(**{"display_assist_replies": "off"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_END, {"text": "Wie ist das Wetter?"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Heute ist es sonnig mit 12 Grad."})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_END, None)
    await sync(cli)
    await asyncio.sleep(0.6)
    check(_canvas() == base, "Assist replies off: a reply shows nothing")
    b.set(**{"display_assist_replies": "on"})

    # lifecycle: repeated TTS_START clears the old fact (also when the new reply states none); switching the setting
    # off clears a visible fact; an error clears it; played() never clears a manual text that replaced it
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Heute ist es sonnig mit 12 Grad."})
    check(await wait_text("\u2600 12\xb0C", 4), "lifecycle: first fact shown")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Ich habe das Licht eingeschaltet."})
    check(await wait_base(base, 4), "repeated TTS_START with no fact clears the old fact")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Es ist neblig bei 5,5 Grad."})
    check(await wait_text("\U0001f32b 5.5\xb0C", 4), "repeated TTS_START replaces with the new fact")
    b.set(**{"display_assist_replies": "off"})
    check(await wait_base(base, 4), "switching Show Assist replies off clears the visible fact")
    b.set(**{"display_assist_replies": "on"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Es ist neblig bei 5,5 Grad."})
    check(await wait_text("\U0001f32b 5.5\xb0C", 4), "fact shown before an error")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_ERROR, {"code": "tts-error", "text": "Etwas ist schiefgelaufen."})
    check(await wait_base(base, 4), "an error clears the visible fact")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_END, None)
    await sync(cli)

    # a manual text replacing a reply is never cleared by played()
    b.set(**{"display_text_timeout": 30})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_END, {"text": "Wie ist die Temperatur?"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Die Temperatur betr\xe4gt 21 Grad."})
    check(await wait_text("21\xb0C", 4), "manual-protection: reply fact shown")
    st, _, _ = b.call("POST", "/api/display/text", json.dumps({"text": "manual"}).encode())
    check(st == 200 and await wait_text("manual"), "manual text replaces the reply fact")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_END, {"url": f"http://127.0.0.1:{HTTP_PORT}/a.wav"})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_END, None)
    await sync(cli)
    await asyncio.sleep(1.0)
    check(await wait_text("manual", 2), "played() leaves manual text alone")
    st, _, _ = b.call("POST", "/api/display/text", json.dumps({"text": ""}).encode())
    check(st == 200 and await wait_base(base, 4), "empty manual text clears it")
    b.set(**{"display_text_timeout": 1})

    # a reply that is cancelled by the action button goes at once
    pos = len(e.log()); va.stopped.clear()
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_END, {"text": "Wie ist der Akkustand?"})
    check(await until(lambda: "transcript: Wie ist der Akkustand?" in e.log()[pos:], 5), "the run is in thinking")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "45 Prozent."})
    check(await wait_text("45%", 4), "Assist reply: 45% by the question's subject")
    e.proc.send_signal(signal.SIGUSR2)                  # the action button cancels the reply
    await until(lambda: va.stopped == [True], 5)
    check(await wait_base(base, 3), "cancelled: the reply's fact is cleared at once")
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_END, None)

    # the next run starts at the Echo (the wake word, SIGUSR1; Home Assistant then reports it): a manual text stays
    # through a cancelled run and its late reply shows nothing
    b.set(**{"display_text_timeout": 30})
    st, _, _ = b.call("POST", "/api/display/text", json.dumps({"text": "ok"}).encode())
    check(st == 200 and await wait_text("ok"), "manual text shown")
    va.started.clear(); va.stopped.clear()
    e.proc.send_signal(signal.SIGUSR1)                  # the wake word starts a run at the Echo
    await until(lambda: va.started.is_set(), 5)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_START, None)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_STT_END, {"text": "Wie ist das Wetter?"})
    await until(lambda: va.mic is not None and len(e.log()) > pos, 2)
    await asyncio.sleep(0.4)
    e.proc.send_signal(signal.SIGUSR2)                  # cancelled before its reply: nothing shown, manual text stays
    await until(lambda: va.stopped == [True], 5)
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_TTS_START, {"text": "Heute ist es sonnig mit 12 Grad."})
    cli.send_voice_assistant_event(Ev.VOICE_ASSISTANT_RUN_END, None)
    await sync(cli)
    await asyncio.sleep(0.8)
    check(await wait_text("ok", 2), "a cancelled run's late reply shows nothing; the manual text stays")

run(main, (PORT, HTTP_PORT, WEB, HTTPS_PORT, SELF_PORT), {"HASSMIC_FAKE_DISPLAY": LEDS, "HASSMIC_LED_ROOT": LEDS}, log=True, binary="hassmic-host-clock")
