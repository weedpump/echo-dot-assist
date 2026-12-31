#!/usr/bin/env python3
"""The clock display (display.c) with matrix text, as Home Assistant and the settings page have it: the clock
entities and clock_show, the matrix settings (uppercase, text timeout, scroll speed), and the free-text web and HA
APIs (matrix_display_text entity and action) over build/hassmic-host-clock with stand-ins of an AW21036's files and
the independently created display_font.json glyph map.  What is drawn is checked dot for dot against the fixture
(tests/unit/displaytext_test.c holds the same rules on the C side)."""
import asyncio, json, os, tempfile
os.environ.setdefault("HASSMIC_LOG_TOPICS", "all")
from aioesphomeapi import NumberInfo, SelectInfo, SwitchInfo, SwitchState, TextInfo, TextState, NumberState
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
    check(isinstance(by.get("matrix_display_uppercase"), SwitchInfo)
          and isinstance(by.get("display_text_timeout"), NumberInfo) and isinstance(by.get("display_scroll_speed"), NumberInfo)
          and (by["display_scroll_speed"].min_value, by["display_scroll_speed"].max_value) == (1, 20)
          and isinstance(by.get("matrix_display_text"), TextInfo) and by["matrix_display_text"].max_length == 255,
          "matrix_display_uppercase, display_text_timeout, display_scroll_speed, matrix_display_text listed")
    services = (await c.list_entities_services())[1]
    svc_txt = next((s for s in services if s.name == "matrix_display_text"), None)
    check(svc_txt is not None and [a.name for a in svc_txt.args] == ["text"] and any(s.name == "clock_show" for s in services),
          "actions: matrix_display_text and clock_show")
    await until(lambda: isinstance(ha.last(by["matrix_display_uppercase"].key, SwitchState), bool)
                and ha.last(by["display_scroll_speed"].key, NumberState) is not None)
    check(ha.last(by["matrix_display_uppercase"].key, SwitchState) is True
          and ha.last(by["display_scroll_speed"].key, NumberState) == 6,
          "uppercase on, scroll speed 6 columns/s by default")

    # the face at rest (dashes: no time set), captured for "returns to what showed before" checks
    await asyncio.sleep(0.6)
    base = _canvas()
    check(base is not None and base != _draw("hi", 0), "the face is drawn at rest")

    # settings through the signed page: restored settings persist, and the text timeout is the one the APIs use
    b = e.page
    for name, value in (("display_text_timeout", 4), ("display_uppercase", "off"), ("display_scroll_speed", 9)):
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

run(main, (PORT, HTTP_PORT, WEB, HTTPS_PORT, SELF_PORT), {"HASSMIC_FAKE_DISPLAY": LEDS, "HASSMIC_LED_ROOT": LEDS}, log=True, binary="hassmic-host-clock")
