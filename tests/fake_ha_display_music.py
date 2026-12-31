#!/usr/bin/env python3
"""Sendspin music metadata on the clock display (display.c's music layer): a fake Music Assistant (aiosendspin) connects
to build/hassmic-host-clock with stand-ins of the clock's LED files and the independently created display_font.json fixture:
the metadata role is announced (only with a display of ours), "Artist - Title" scrolls or centres (capitals with the
default uppercase setting), a title shows one pass then the face returns while the music plays and a new track shows
it again, stopping shows the pause mark for two seconds and then the face, and starting again without metadata shows
no stale title."""
import asyncio, os, shutil, subprocess, sys, tempfile
os.environ.setdefault("HASSMIC_LOG_TOPICS", "all")
from esphome_common import ROOT, check, port_open, until
from webclient import wait_port
from aiosendspin.noise import Identity, InMemoryServerPairingStore
from aiosendspin.server import SendspinServer, ClientAddedEvent
from aiosendspin.server.roles.metadata.state import Metadata
import sendspin_compat  # noqa: F401  (set_multichannel_group before aiosendspin 14)

PORT, HTTP_PORT = 16976, 16977

LEDS = tempfile.mkdtemp(prefix="hm-display-music-")
for _n in range(3):
    _d = f"{LEDS}/aw21036:frame_{_n}"; os.makedirs(_d + "/device")
    for _f, _t in (("frame", ""), ("brightness", "9"), ("device/whitebalance", "1 1 1")): open(f"{_d}/{_f}", "w").write(_t + "\n")
shutil.copyfile(f"{ROOT}/tests/unit/display_font.json", f"{LEDS}/LEDSegmentConfig.json")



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

FONT = {}
for _k, _dots in __import__("json").load(open(f"{ROOT}/tests/unit/display_font.json"))[0]["Characters"].items():
    if len(_k) != 1 or _k in ("\ufe0e", "\ufe0f"): continue
    _cols = [0] * (max((i // 5 for i in _dots), default=-1) + 1 if _dots else 2)
    for _i in _dots: _cols[_i // 5] |= 1 << (_i % 5)
    FONT[_k] = (len(_cols), _cols)
for _k, _v in OWN.items(): FONT.setdefault(_k, _v)

def _layout(text):
    glyphs, width = [], 0
    for ch in text:
        if ch in ("\ufe0e", "\ufe0f"): continue
        g = FONT.get(ch) or FONT.get(ch.upper()) or FONT.get("?") or FONT.get(" ")
        if not g: continue
        if glyphs: width += 1
        glyphs.append((g, width)); width += g[0]
    return glyphs, width

def _draw(text, shift=0):
    glyphs, width = _layout(text)
    canvas = [["."] * 21 for _ in range(5)]
    centered = width <= 21
    pos = 0 if centered else shift % (width + 4)
    x0 = (21 - width) // 2 if centered else 0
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
    _, width = _layout(text)
    return [_draw(text, 0)] if width <= 21 else [_draw(text, s) for s in range(width + 4)]

def _canvas():
    frames = [open(f"{LEDS}/aw21036:frame_{n}/frame").read().split("\n")[0] for n in range(3)]
    if any(len(f) != 72 for f in frames): return None
    canvas = [["."] * 21 for _ in range(5)]
    for r in range(5):
        for c in range(21):
            chain = c * 5 + r + 1
            chip, ch = divmod(chain, 36)
            v = int(frames[chip][ch * 2:ch * 2 + 2], 16)
            if v not in (0, 0x6f): return None
            if v: canvas[r][c] = "#"
    return ["".join(row) for row in canvas]

async def wait_text(text, timeout=5.0):
    end = asyncio.get_running_loop().time() + timeout
    while asyncio.get_running_loop().time() < end:
        c = _canvas()
        if c is not None and c in _expected(text): return True
        await asyncio.sleep(0.03)
    return False

async def wait_away(text, timeout=5.0):
    exp = _expected(text)
    end = asyncio.get_running_loop().time() + timeout
    while asyncio.get_running_loop().time() < end:
        c = _canvas()
        if c is not None and c not in exp: return True
        await asyncio.sleep(0.03)
    return False

async def main():
    state = tempfile.mkdtemp(prefix="hm-display-music-state-")
    logpath = os.path.join(state, "log")
    env = dict(os.environ, HASSMIC_LOG_TOPICS="all", HASSMIC_STATE=state, HASSMIC_MUSIC=os.path.join(state, "music.raw"),
               HASSMIC_SETTINGS=os.path.join(state, "settings"), HASSMIC_OUTPUT_LATENCY_MS="0",
               HASSMIC_ANNOUNCE_TIMES="2 4", HASSMIC_FAKE_ADDRS=os.path.join(state, "addrs"),
               HASSMIC_FAKE_DISPLAY=LEDS, HASSMIC_LED_ROOT=LEDS,
               HASSMIC_ARB_ADDR="127.255.255.255", HASSMIC_MDNS_FILE=os.path.join(state, "mdns"),
               HASSMIC_CAP=f"{ROOT}/testdata/alexa_espeak.raw", HASSMIC_PLAY=os.path.join(state, "play.raw"))
    open(env["HASSMIC_FAKE_ADDRS"], "w").write("127.0.0.1\n")
    open(env["HASSMIC_PLAY"], "wb").close()
    open(os.path.join(state, "sendspin.unpaired"), "w").write("1")       # unpaired access on, read at the start
    log = open(logpath, "w")
    proc = subprocess.Popen([f"{ROOT}/build/hassmic-host-clock", "-p", str(HTTP_PORT), "-z", str(PORT), "-L", "-o", "0", "-a", "0", "-W", "0"],
                            env=env, stderr=log)
    loop = asyncio.get_running_loop()
    server = SendspinServer(loop, Identity.generate(), "fake-ma", pairing_store=InMemoryServerPairingStore(), allow_noncompliant_clients=False)
    added = asyncio.Queue()
    server.add_event_listener(lambda _s, ev: isinstance(ev, ClientAddedEvent) and added.put_nowait(ev.client_id))
    try:
        await until(lambda: port_open(PORT), 5)
        await server.start_server(port=PORT + 4, discover_clients=False)
        server.connect_to_client(f"ws://127.0.0.1:{PORT}/sendspin", retry_initial_connection=True)
        cid = await asyncio.wait_for(added.get(), 15)
        await (server.approve_unpaired(cid) if hasattr(server, "approve_unpaired") else server.trust_unpaired(cid))
        await until(lambda: (c := server.get_client(cid)) is not None and c.role("player@v1") is not None, 15)
        client = server.get_client(cid)
        check(client.role("player@v1") is not None and client.role("metadata@v1") is not None,
              f"player and metadata roles active (the display announces metadata@v1): {client.active_role_ids}")
        group = client.group
        await asyncio.sleep(0.6)
        # a title: Artist - Title, capitalised (display_uppercase on by default), scrolling if it is long
        meta = group.group_role("metadata")
        check(meta is not None, "the group's metadata role is there")
        meta.set_metadata(Metadata(artist="The Band", title="My Song"))
        group.start_stream()
        check(await wait_text("THE BAND - MY SONG", 5), "metadata: THE BAND - MY SONG shown (capitals, scrolling)")
        # a new track replaces it (no stale title)
        meta.set_metadata(Metadata(artist="a", title="c"))
        check(await wait_text("A - C", 5), "new metadata: A - C replaces the old title")
        check(await wait_away("THE BAND - MY SONG", 2), "the old title is gone")
        # a title shows for one pass (3 s when it fits), then the face returns while the music still plays;
        # a new track's metadata shows it again
        check(await wait_away("A - C", 5), "after its 3 s the face is back while the music still plays")
        meta.set_metadata(Metadata(artist="new", title="song"))
        check(await wait_text("NEW - SONG", 5), "a new track shows its title again")
        # stopping: the pause mark for two seconds, then the face
        await group.stop()
        check(await wait_text("\u23f8", 4), "stopped: the pause mark ⏸")
        check(await wait_away("\u23f8", 4), "after two seconds the pause mark is gone (the face back)")
        check(await wait_away("A - C", 2), "and the title does not come back")
        # starting again with no metadata: no stale title appears
        meta.set_metadata(Metadata())
        group.start_stream()
        await asyncio.sleep(0.8)
        cur = _canvas()
        check(cur is not None and not any(cur in _expected(t) for t in ("A - C", "THE BAND - MY SONG")),
              "playing again without metadata: no stale title")
        await group.stop()
        # a server disconnect clears a title still shown (no stale metadata)
        group.start_stream()
        meta.set_metadata(Metadata(artist="last", title="track"))
        check(await wait_text("LAST - TRACK", 5), "disconnect test: LAST - TRACK shown")
        await server.close()
        check(await wait_away("LAST - TRACK", 5), "disconnect clears the stale title")
    finally:
        try: await server.close()
        except Exception: pass
        proc.terminate(); proc.wait()
        log.close()
    if check.failed:
        print("     the player's log, last lines:\n" + "".join("       " + l for l in open(logpath, errors="replace").read().splitlines(True)[-40:]))
    print("FAILED" if check.failed else "all good")
    sys.exit(1 if check.failed else 0)

asyncio.run(main())
