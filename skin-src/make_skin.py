#!/usr/bin/env python3
"""Turns layout.py and the painted background into TUI.json, Q-Links.json and the images.

The old generator drew the whole machine - enclosure, bezels, every button face - across three
pages. None of that is needed now: the background is painted and holds the entire front panel,
so this one draws only what has to change as you use it.

  * the display, as two film strips of sixty-four frames, one per character code
  * a lit overlay for each button size, shown while that button is down
  * the Gotek's dial

Two rules the firmware does not forgive:
  * it never scales an image, so an entry's bounds must equal its strip's frame exactly
  * film strips stack vertically; frame height is image height over numFrames

And one it does not document: a custom component instance needs a data block naming its handle.
Without it the whole file fails to parse and the plugin loads to a blank screen.
"""
import json
import math
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import layout

ART = os.path.join(HERE, "art")
OUT = os.path.join(os.path.dirname(HERE), "skins")

W, H = layout.W, layout.H
P = json.load(open(os.path.join(os.path.dirname(HERE), "build", "params.json")))
if isinstance(P, dict):
    P = P.get("params", P)
BYNAME = {p["name"]: p for p in P}


def idx(name):
    if name not in BYNAME:
        raise SystemExit("layout names a parameter the plugin does not have: %r" % name)
    return BYNAME[name]["index"]


def steps(name):
    p = BYNAME.get(name)
    ch = p.get("choices") if p else None
    return list(ch) if ch else None


# ------------------------------------------------------------------ JSON machinery
def obj(*pairs):
    return dict(pairs)


def bounds(rect, focus="No", show="Show", when="Always"):
    return obj(("version", 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", show),
               ("whenVisible", when), ("boundsType", "Absolute"),
               ("bounds", "%d %d %d %d" % tuple(int(v) for v in rect)))


def entry(name, typ, data, rect, focus="No", when="Always"):
    return obj(("version", 2),
               ("componentData", obj(("version", 1), ("name", name), ("type", typ), ("data", data))),
               ("handle remapping", obj(("version", 1), ("map", []))),
               ("bounds", bounds(rect, focus, "Show", when)))


def action(on, handler, extra=""):
    return obj(("version", 1), ("onAction", on), ("handler", handler),
               ("handleName", "Data"), ("additionalData", extra))


def focus_entry(w, h):
    return entry("focus", "Focus",
                 # Outline only. A translucent fill here reads as a held button, which is
                 # exactly how a focused one looked: you tap LOAD, it fires and clears, and the
                 # focus highlight left behind makes it seem stuck down.
                 obj(("version", 1), ("backgroundColour", "00000000"), ("outlineColour", "ffe81f40"),
                     ("backgroundInset", 2.0), ("outlineThickness", 2.0)),
                 (0, 0, w, h), when="WhenFocussed")


def component(actions, children, colour="0"):
    return obj(("version", 2), ("actions", actions),
               ("backgroundData", obj(("version", 1),
                                      ("focussed", obj(("version", 1), ("colour", colour), ("image", ""))),
                                      ("unfocussed", obj(("version", 1), ("colour", colour), ("image", ""))))),
               ("ignoreMousePresses", False), ("disableCoarseDataWheel", False),
               ("componentsData", children))


DEFS = {}


def use(name, make):
    if name not in DEFS:
        DEFS[name] = make()
    return name


def slot(param, comp, rect, focus="Yes", extra=None):
    """An instance of a custom component, bound to one parameter.

    The data block is the part that is easy to leave out and fatal to leave out."""
    return obj(("version", 2),
               ("componentData", obj(("version", 1), ("name", param), ("type", comp),
                                     ("data", obj(("version", 1), ("handleName", "Data"))))),
               ("handle remapping", obj(("version", 1),
                                        ("map", [obj(("key", "Data"),
                                                     ("value", "Parameter %d" % idx(param)))]
                                                + [obj(("key", k), ("value", "Parameter %d" % idx(v)))
                                                   for k, v in (extra or {}).items()]))),
               ("bounds", bounds(rect, focus)))


# ------------------------------------------------------------------ the control kinds
def push_comp(w, h, focusable=False):
    """A panel button: the lit overlay, and an invisible momentary button over it.

    The face is painted into the background, so pressing only has to add light. The overlay is
    a two frame strip - nothing, then a soft glow the shape of the button."""
    key = "push_%dx%d%s" % (w, h, "_f" if focusable else "")
    img = "lit_%dx%d.png" % (w, h)

    def make():
        return component(
            [action("Mouse Down", "Q-Link")] if focusable else [],
            ([focus_entry(w, h)] if focusable else []) + [
             entry("lit", "Image",
                   obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"),
                       ("image", img), ("numFrames", 2), ("handleName", "Data")),
                   (0, 0, w, h)),
             entry("hit", "Button",
                   obj(("version", 2), ("onImage", "clear_%dx%d.png" % (w, h)),
                       ("offImage", "clear_%dx%d.png" % (w, h)),
                       ("buttonId", 1), ("numButtonsInGroup", 2), ("handleName", "Data"),
                       ("gestureBehaviour", "Instant")),
                   (0, 0, w, h))])
    STRIPS[(w, h)] = True
    return use(key, make)


def latch_comp(w, h):
    """A button that stays down. The group of one flips the parameter between its ends rather
    than setting it, and the plugin holds the key for as long as it reads one."""
    key = "latch_%dx%d" % (w, h)
    img = "lit_%dx%d.png" % (w, h)

    def make():
        return component(
            [action("Mouse Down", "Q-Link")],
            [focus_entry(w, h),
             entry("lit", "Image",
                   obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"),
                       ("image", img), ("numFrames", 2), ("handleName", "Data")),
                   (0, 0, w, h)),
             entry("hit", "Button",
                   obj(("version", 2), ("onImage", "clear_%dx%d.png" % (w, h)),
                       ("offImage", "clear_%dx%d.png" % (w, h)),
                       ("buttonId", 1), ("numButtonsInGroup", 1), ("handleName", "Data"),
                       ("gestureBehaviour", "Instant")),
                   (0, 0, w, h))])
    STRIPS[(w, h)] = True
    return use(key, make)


def text_comp(w, h, size):
    """A parameter's value as text. This is the widget the three-page skin used for the disk
    name and it is known to work on hardware, which a bare Label is not."""
    return use("text_%dx%d_%d" % (w, h, size), lambda: component(
        [action("Mouse Down", "Q-Link")],
        [entry("v", "Knob",
               obj(("version", 4), ("knobType", "ValueSlider"),
                   ("textStyle", obj(("version", 1),
                                     ("font", obj(("version", 1), ("name", "Titillium Web"),
                                                  ("style", "Regular"), ("height", float(size)))),
                                     ("colour", "ffbfe9ff"),
                                     ("justification", "horizontallyCentred verticallyCentred"),
                                     ("case", "Original"))),
                   ("dragOrientation", "Vertical"), ("handleName", "Data")),
               (0, 0, w, h))]))


def pick_comp(w, h, value, nvalues):
    """One button of a several-way choice: pressing it sets the parameter to its own value.

    No focus ring, for the same reason the panel buttons have none."""
    key = "pick_%dx%d_%d" % (w, h, value)
    img = "lit_%dx%d.png" % (w, h)

    def make():
        return component(
            [],
            [
             entry("lit", "Image",
                   obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"),
                       ("image", img), ("numFrames", 2), ("handleName", "Data")),
                   (0, 0, w, h)),
             entry("hit", "Button",
                   obj(("version", 2), ("onImage", "clear_%dx%d.png" % (w, h)),
                       ("offImage", "clear_%dx%d.png" % (w, h)),
                       ("buttonId", value), ("numButtonsInGroup", nvalues), ("handleName", "Data"),
                       ("gestureBehaviour", "Instant")),
                   (0, 0, w, h))])
    STRIPS[(w, h)] = True
    return use(key, make)


def dial_comp(size, frames):
    """The Gotek's encoder. Turning it picks an image; pushing the data wheel loads it.

    Enter Pressed goes to Toggle Switch on a second handle rather than to the knob overlay,
    because loading is what you want from a wheel push on a disk browser. Toggle Switch flips
    the handle between its ends, and the plugin puts Insert back to zero once it has acted on
    it, so every push loads again rather than only every other one. The overlay is still on
    the double tap."""
    key = "dial_%d" % size
    return use(key, lambda: component(
        [action("Mouse Down", "Q-Link"),
         action("Double Click", "Show Overlay", "knob overlay"),
         obj(("version", 1), ("onAction", "Enter Pressed"), ("handler", "Toggle Switch"),
             ("handleName", "Load"), ("additionalData", ""))],
        [focus_entry(size, size),
         entry("knob", "Knob", obj(("version", 2), ("knobType", "FilmStrip"),
                                   ("filmStrip", "gotek_dial.png"), ("numFrames", frames),
                                   ("invert", False), ("handleName", "Data")),
               (0, 0, size, size))]))


def cell_entry(param, image, frames, rect):
    """One character of the display: a film strip stepped by the parameter, no input."""
    return entry("c", "Image",
                 obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"),
                     ("image", image), ("numFrames", frames),
                     ("handleName", "Parameter %d" % idx(param))),
                 rect)


def label_entry(param, rect, height, colour="ffbfe9ff"):
    """A parameter's formatted value as text. The plugin overrides formatValue for the disk
    name, so this shows the name rather than a number."""
    return obj(("version", 2),
               ("componentData", obj(("version", 1), ("name", param), ("type", "Label"),
                                     ("data", obj(("version", 1),
                                                  ("textStyle", obj(("version", 1),
                                                                    ("font", obj(("version", 1),
                                                                                 ("name", "Titillium Web"),
                                                                                 ("style", "Regular"),
                                                                                 ("height", float(height)))),
                                                                    ("colour", colour),
                                                                    ("justification", "horizontallyCentred verticallyCentred"),
                                                                    ("case", "Original"))),
                                                  ("type", "Value"), ("handleName", "Data"))))),
               ("handle remapping", obj(("version", 1),
                                        ("map", [obj(("key", "Data"),
                                                     ("value", "Parameter %d" % idx(param)))]))),
               ("bounds", bounds(rect)))


STRIPS = {}


def tab_entries(tab):
    out = [entry("bg", "Image",
                 obj(("version", 2), ("imageType", "Regular"), ("colour", "0"),
                     ("image", tab.get("background", layout.BACKGROUND))),
                 (0, 0, W, H))]
    for c in tab["controls"]:
        kind = c[0]
        if kind == "vfd":
            _, p, x, y, w, h = c
            out.append(cell_entry(p, "vfd_char.png", 64, (x, y, w, h)))
        elif kind == "ann":
            _, p, x, y, w, h = c
            out.append(cell_entry(p, "vfd_ann.png", 64, (x, y, w, h)))
        elif kind == "push":
            _, p, x, y, w, h = c
            f = p in getattr(layout, "FOCUSABLE", ())
            out.append(slot(p, push_comp(w, h, f), (x, y, w, h), focus="Yes" if f else "No"))
        elif kind == "pick":
            _, p, x, y, w, h, val = c
            n = len(steps(p) or []) or 2
            out.append(slot(p, pick_comp(w, h, val, n), (x, y, w, h), focus="No"))
        elif kind == "dial":
            _, p, x, y, w, h = c
            wheel = layout.TABS[0].get("wheel_press")
            out.append(slot(p, dial_comp(w, DIAL_FRAMES), (x, y, w, h),
                            extra={"Load": wheel[1]} if wheel and wheel[0] == p else None))
        elif kind == "led":
            _, p, x, y, w, h = c
            out.append(cell_entry(p, "led.png", layout.LED_FRAMES, (x, y, w, h)))
        elif kind == "latch":
            _, p, x, y, w, h = c
            out.append(slot(p, latch_comp(w, h), (x, y, w, h), focus="No"))
        elif kind == "text":
            _, p, x, y, w, h, size = c
            out.append(slot(p, text_comp(w, h, size), (x, y, w, h)))
        elif kind == "label":
            _, p, x, y, w, h, size = c
            out.append(label_entry(p, (x, y, w, h), size))
        else:
            raise SystemExit("unknown control kind %r" % kind)
    return out


def overlay(typ, first_version, extra, bg):
    return ('{"version": 2, "actions": [], "backgroundData": {"version": 1, "focussed": {"version": 1, "colour": "%s", "image": ""}, '
            '"unfocussed": {"version": 1, "colour": "%s", "image": ""}}, "ignoreMousePresses": true, "disableCoarseDataWheel": false, '
            '"componentsData": [{"version": 2, "componentData": {"version": 1, "name": "overlay", "type": "%s", "data": {"version": %d, "version": 1, '
            '"actions": [{"version": 1, "onAction": "Focus Lost", "handler": "Focus Lost", "handleName": "Focus Lost", "additionalData": ""}], %s"handleName": "Data"}}, '
            '"handle remapping": {"version": 1, "map": []}, "bounds": {"version": 1, "acceptsHWFocus": "Yes", "showWhenDataModelInvalid": "Show", '
            '"whenVisible": "Always", "boundsType": "Absolute", "bounds": "0 0 1280 800"}}]}') % (bg, bg, typ, first_version, extra)


DIAL_FRAMES = 65


def write_tui():
    tabs = []
    for tab in layout.TABS:
        root = component([], tab_entries(tab), colour="ff0a0a0b")
        tabs.append(obj(("version", 1), ("tabName", tab["name"]), ("fnKeyIndex", tab["fn"]),
                        ("fnKeySubIndex", 0), ("componentDefinition", root),
                        ("qlinkBoundsData", ["%d %d %d %d" % r for r, _ in tab["banks"]])))
    knob_extra = ('"overlayType": "Knob With Header", "scaleType": "Linear", '
                  '"polarityType": "Unipolar", "showMinusSign": true, ')
    raw = {"@@KNOB@@": overlay("KnobOverlay", 2, knob_extra, "0")}
    defs = [obj(("key", k), ("value", v)) for k, v in DEFS.items()]
    defs += [obj(("key", "knob overlay"), ("value", "@@KNOB@@"))]
    named = dict(getattr(layout, "STEP_NAMES", {}))
    repl = []
    for p in P:
        st = named.get(p["name"]) or steps(p["name"])
        if st:
            repl.append(obj(("key", "Parameter %d" % p["index"]), ("value", st)))
    page = obj(("pageData", obj(("version", 1),
                                ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                                             ("localComponentDefinitions", defs))),
                                ("replacementStrings", repl),
                                ("info", obj(("version", 1), ("type", "CompleteDescription"))),
                                ("tabs", tabs))))
    s = json.dumps(page, indent=1)
    for k, v in raw.items():
        assert s.count('"%s"' % k) == 1
        s = s.replace('"%s"' % k, v)
    open(os.path.join(OUT, "TUI.json"), "w").write(s + "\n")


def write_qlinks():
    """Two banks: the arrows, and the Gotek's dial. The sixteen knobs are four groups of four
    and the MPC highlights the group whose control you last touched; a slot left at -1 is a
    knob that does nothing, which is what the brief asks for everywhere else."""
    maps = []
    for tab in layout.TABS:
        q = {n: -1 for n in range(1, 17)}
        for col, (_, names) in enumerate(tab["banks"]):
            for r, name in enumerate(names):
                if name:
                    q[13 + col - 4 * r] = idx(name)
        maps.append(obj(("Tab", tab["fn"] + 1), ("SubTab", 1), ("Bank Direction", "Column"),
                        ("Q-Links", obj(*[("Q-Link %d" % n, q[n]) for n in range(1, 17)]))))
    prog = [n for _, names in layout.TABS[0]["banks"] for n in names if n]
    pq = {n: -1 for n in range(1, 17)}
    for i, name in enumerate(prog[:16]):
        pq[13 + (i // 4) - 4 * (i % 4)] = idx(name)
    doc = obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
              ("Screen Mode Q-Links", obj(("version", 4), ("map", maps))),
              ("Program Mode Q-Links", obj(*[("Q-Link %d" % n, pq[n]) for n in range(1, 17)])))
    json.dump(doc, open(os.path.join(OUT, "Q-Links.json"), "w"), indent=1)


# ------------------------------------------------------------------ the images
# The EPS's own fifteen-segment patterns for codes $20-$5F, from the emulator's vfd_art.h, so
# the characters are shaped as they are on the hardware.
VFD_CHARSET = [
    0x0000, 0x4c3f, 0x0220, 0x4006, 0x12ed, 0x40db, 0x2279, 0x0400,
    0x40cf, 0x40e6, 0x3fc0, 0x12c0, 0x0800, 0x00c0, 0x4000, 0x0c00,
    0x0c3f, 0x0006, 0x00db, 0x00cf, 0x00e6, 0x00ed, 0x00fd, 0x0007,
    0x00ff, 0x00ef, 0x40ed, 0x40fd, 0x2400, 0x00c8, 0x0900, 0x10a3,
    0x02bb, 0x00f7, 0x128f, 0x0039, 0x120f, 0x00f9, 0x00f1, 0x00bd,
    0x00f6, 0x1209, 0x001e, 0x2470, 0x0038, 0x0536, 0x2136, 0x003f,
    0x00f3, 0x203f, 0x20f3, 0x00ed, 0x1201, 0x003e, 0x0c30, 0x2836,
    0x2d00, 0x1500, 0x0c09, 0x4007, 0x40ff, 0x40ef, 0x0000, 0x0008,
]
VFD_ON = (120, 255, 225)
VFD_OFF = (16, 44, 42)


def vfd_strip(path, w, h, ss=3):
    """Sixty-four frames, one per character code, drawn supersampled then reduced."""
    m = max(3, int(round(w * 0.18)))
    x0, x2 = m, w - m
    x1 = (x0 + x2) / 2.0
    y0, y2 = m, h - m
    y1 = (y0 + y2) / 2.0
    seg = [((x0, y0), (x2, y0)), ((x2, y0), (x2, y1)), ((x2, y1), (x2, y2)), ((x0, y2), (x2, y2)),
           ((x0, y1), (x0, y2)), ((x0, y0), (x0, y1)), ((x0, y1), (x1, y1)), ((x1, y1), (x2, y1)),
           ((x0, y0), (x1, y1)), ((x1, y0), (x1, y1)), ((x2, y0), (x1, y1)), ((x0, y2), (x1, y1)),
           ((x1, y1), (x1, y2)), ((x2, y2), (x1, y1))]
    thick = max(2, int(round(min(w, h) * 0.085)))
    strip = Image.new("RGBA", (w, h * 64), (0, 0, 0, 0))
    for code in range(64):
        pat = VFD_CHARSET[code]
        big = Image.new("RGBA", (w * ss, h * ss), (0, 0, 0, 0))
        d = ImageDraw.Draw(big)
        for s, ((ax, ay), (bx, by)) in enumerate(seg):
            on = bool(pat & (1 << s))
            col = VFD_ON if on else VFD_OFF
            d.line([(ax * ss, ay * ss), (bx * ss, by * ss)],
                   fill=col + (255 if on else 210,), width=thick * ss)
        strip.paste(big.resize((w, h), Image.LANCZOS), (0, code * h))
    strip.save(path)


def lit_strip(path, w, h):
    """Two frames: nothing, then the button lit. The face is in the background already, so this
    only adds light - a soft inner glow inside a rounded rectangle the size of the face."""
    im = Image.new("RGBA", (w, h * 2), (0, 0, 0, 0))
    r = max(3, min(w, h) // 5)
    glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(glow)
    d.rounded_rectangle([1, 1, w - 2, h - 2], radius=r, fill=(255, 238, 200, 92))
    d.rounded_rectangle([1, 1, w - 2, h - 2], radius=r, outline=(255, 246, 225, 180), width=2)
    glow = glow.filter(ImageFilter.GaussianBlur(1.2))
    im.paste(glow, (0, h))
    im.save(path)


def clear_png(path, w, h):
    Image.new("RGBA", (w, h), (0, 0, 0, 0)).save(path)


def dial_strip(path, size, frames):
    """The Gotek's encoder. The artwork has one painted on, but it cannot turn, so this is drawn
    over it: a dark knurled cap with a bright index mark, sized to cover the painted one."""
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    ss = 4
    for f in range(frames):
        a = math.radians(-135.0 + 270.0 * f / float(frames - 1))
        big = Image.new("RGBA", (size * ss, size * ss), (0, 0, 0, 0))
        d = ImageDraw.Draw(big)
        c = size * ss / 2.0
        rad = c - 2 * ss
        for i in range(int(rad), 0, -1):
            t = i / rad
            v = int(26 + 52 * (1.0 - t) ** 1.5)
            d.ellipse([c - i, c - i, c + i, c + i], fill=(v, v, v + 2, 255))
        d.ellipse([c - rad, c - rad, c + rad, c + rad], outline=(12, 12, 12, 255), width=2 * ss)
        # the index mark
        x1, y1 = c + math.sin(a) * rad * 0.30, c - math.cos(a) * rad * 0.30
        x2, y2 = c + math.sin(a) * rad * 0.86, c - math.cos(a) * rad * 0.86
        d.line([(x1, y1), (x2, y2)], fill=(226, 232, 238, 255), width=3 * ss)
        strip.paste(big.resize((size, size), Image.LANCZOS), (0, f * size))
    strip.save(path)


def background():
    """The painted panel, with the Gotek's two lines of text taken off its screen.

    The artwork has a photographed Gotek showing DSKA0005 and 011/023, which is a picture of
    someone else's disk. The live values are drawn over that area, so the baked text has to go
    or the two print on top of each other.

    Copying clean rows over the text tiles a visible stripe, because no two rows of a backlit
    panel are the same brightness. Taking the median along each row instead gives that row's
    own background - text is a minority of the pixels, so it drops out - and filling the screen
    with it keeps the top-to-bottom gradient while removing the lettering and the little icon
    in the corner together.
    """
    im = Image.open(os.path.join(ART, layout.BACKGROUND)).convert("RGBA")
    px = im.load()
    x0, x1 = layout.GOTEK_TEXT_X
    y0, y1 = layout.GOTEK_SCREEN_INNER
    # The median is not low enough: the lettering is bold and covers more than half of the rows
    # it sits on, so the middle pixel of those rows is text. A low percentile lands in the
    # backlight instead, and smoothing the result down the screen removes the step that leaves
    # where a line of text started and stopped.
    cols = []
    for y in range(y0, y1):
        row = sorted((px[x, y] for x in range(x0, x1)), key=lambda c: c[0] + c[1] + c[2])
        cols.append(row[len(row) // 5])

    sm = []
    for i in range(len(cols)):
        lo, hi = max(0, i - 4), min(len(cols), i + 5)
        win = cols[lo:hi]
        sm.append(tuple(int(round(sum(c[k] for c in win) / float(len(win)))) for k in range(4)))

    for i, y in enumerate(range(y0, y1)):
        for x in range(x0, x1):
            px[x, y] = sm[i]

    # The eight lamps are painted lit. The live ones are drawn over the top, so an instrument
    # the machine says is empty would still glow through. Clean panel from just below the row
    # covers them.
    d0 = layout.LED_CLEAR_DONOR
    for (lx, ly, lw, lh) in layout.LED_CLEAR:
        for i in range(lh):
            src = d0[0] + (i % (d0[1] - d0[0]))
            for x in range(lx, lx + lw):
                px[x, ly + i] = px[x, src]

    # The two disk buttons are not in the photograph, so a real one is stamped where they go
    # and only the label is added. Drawing a face instead reads as a button that is lit,
    # however carefully it is shaded.
    d = ImageDraw.Draw(im, "RGBA")
    font = None
    for cand in ("DejaVuSans-Bold.ttf", "DejaVuSansCondensed-Bold.ttf"):
        for root, _dirs, files in os.walk("/usr/share/fonts"):
            if cand in files:
                font = ImageFont.truetype(os.path.join(root, cand), 13)
                break
        if font:
            break

    # Exactly the button, no margin: a pixel above it is the silkscreen caption, and taking
    # any of that stamps a ghost of the word "LOAD" onto every copy.
    sx, sy, sw, sh = layout.BUTTON_SOURCE
    stamp = im.crop((sx, sy, sx + sw, sy + sh))
    for (bx, by, bw, bh), text in layout.DRAWN_BUTTONS:
        im.paste(stamp, (bx, by))
        if font:
            w_ = d.textlength(text, font=font)
            # The panel's own lettering is a soft light grey, not white.
            d.text((bx + (bw - w_) / 2.0, by + bh / 2.0 - 8), text,
                   fill=(188, 192, 192, 236), font=font)

    # A sunken window for a value that is read rather than pressed, with the panel's own style
    # of small caption above it.
    small = None
    if font:
        small = ImageFont.truetype(font.path, 12)
    for (bx, by, bw, bh), (cx, cy, cw, ch, text) in getattr(layout, "DRAWN_BOXES", ()):
        d.rounded_rectangle([bx - 3, by - 3, bx + bw + 2, by + bh + 2], radius=7,
                            fill=(10, 10, 10, 240))
        for i in range(bh):
            t = i / float(bh - 1)
            v = int(20 + 16 * t)
            d.line([(bx + 1, by + i), (bx + bw - 1, by + i)], fill=(v, v, v + 4, 255))
        d.rounded_rectangle([bx, by, bx + bw - 1, by + bh - 1], radius=5,
                            outline=(78, 78, 76, 180), width=1)
        if small:
            tw = d.textlength(text, font=small)
            d.text((cx + (cw - tw) / 2.0, cy), text, fill=(158, 164, 168, 255), font=small)
    return im


def led_strip(path, w, h):
    """Four frames: dark, selected, loaded, both. The lit colours are sampled from the lamp
    painted into the artwork, so a live lamp matches the photograph it replaces."""
    im = Image.new("RGBA", (w, h * layout.LED_FRAMES), (0, 0, 0, 0))
    ss = 4
    cols = [(46, 42, 36), (236, 190, 96), (240, 72, 56), (250, 128, 64)]
    for f, col in enumerate(cols):
        big = Image.new("RGBA", (w * ss, h * ss), (0, 0, 0, 0))
        d = ImageDraw.Draw(big)
        pad = 2 * ss
        box = [pad, pad + ss, w * ss - pad, h * ss - pad - ss]
        d.rounded_rectangle(box, radius=2 * ss, fill=col + (255,))
        if f:
            # a brighter core, the way a lit lens looks from straight on
            inset = 3 * ss
            d.rounded_rectangle([box[0] + inset, box[1] + inset, box[2] - inset, box[3] - inset],
                                radius=ss, fill=tuple(min(255, int(v * 1.25)) for v in col) + (255,))
        small = big.resize((w, h), Image.LANCZOS)
        if f:
            small = Image.alpha_composite(small, small.filter(ImageFilter.GaussianBlur(1.1)))
        im.paste(small, (0, f * h))
    im.save(path)


def help_background(path):
    """The HELP page: the whole thing is one image, because the page has no controls.

    Same generated panel as the settings page rather than the photograph, so the two
    non-hardware pages look like siblings."""
    im = Image.new("RGBA", (W, H), (0, 0, 0, 255))
    px = im.load()
    rng = 0x2f6e2b1
    for y in range(H):
        t = y / float(H - 1)
        base = 38 - int(12 * t)
        for x in range(W):
            rng = (rng * 1664525 + 1013904223) & 0xffffffff
            n = ((rng >> 16) & 7) - 3
            v = base + n
            px[x, y] = (v, v - 2, v - 5, 255)

    d = ImageDraw.Draw(im, "RGBA")
    here = os.path.dirname(os.path.abspath(__file__))
    fp = os.path.join(here, "fonts", "TitilliumWeb-Bold.ttf")
    fr = os.path.join(here, "fonts", "TitilliumWeb-Regular.ttf")
    # Sized for a seven-inch screen at arm's length, not for a desktop window: the page has
    # room to spare, so spend it on legibility.
    title = ImageFont.truetype(fp, 21)
    head = ImageFont.truetype(fp, 18)
    body = ImageFont.truetype(fr, 18)
    mono = None
    for root, _dirs, files in os.walk("/usr/share/fonts"):
        if "DejaVuSansMono.ttf" in files:
            mono = ImageFont.truetype(os.path.join(root, "DejaVuSansMono.ttf"), 16)
            break

    d.text((60, 44), "HELP", fill=(196, 200, 202, 255), font=title)
    d.line([(60, 70), (W - 60, 70)], fill=(120, 96, 120, 150), width=2)

    y = 92
    for heading, lines in layout.HELP_SECTIONS:
        d.text((60, y), heading, fill=(206, 170, 120, 255), font=head)
        y += 30
        for line in lines:
            # Indented lines are filenames and numbered steps: set them in a mono face so the
            # columns line up and a filename cannot be misread.
            indented = line.startswith("    ")
            f = (mono or body) if indented else body
            d.text((60 + (18 if indented else 0), y), line.strip() if indented else line,
                   fill=(176, 180, 182, 255) if indented else (158, 162, 164, 255), font=f)
            y += 26
        y += 18

    im.save(path)


def setup_background(path):
    """A plain page for the settings, in the panel's own colours rather than the photograph.

    These are not front-panel controls - the machine has no knobs for sound memory or the MIDI
    channel - so putting them on a picture of a front panel would be a lie about the hardware.
    """
    # Generated rather than borrowed. Every clean-looking patch of the photograph turned out
    # to have a page marker or the drive in it, and tiling those stripes the page.
    im = Image.new("RGBA", (W, H), (0, 0, 0, 255))
    px = im.load()
    rng = 0x2f6e2b1
    for y in range(H):
        t = y / float(H - 1)
        base = 38 - int(12 * t)                      # lit from above, like the panel
        for x in range(W):
            rng = (rng * 1664525 + 1013904223) & 0xffffffff
            n = ((rng >> 16) & 7) - 3
            v = base + n
            px[x, y] = (v, v - 2, v - 5, 255)

    d = ImageDraw.Draw(im, "RGBA")
    font = small = None
    for root, _dirs, files in os.walk("/usr/share/fonts"):
        if "DejaVuSans-Bold.ttf" in files:
            font = ImageFont.truetype(os.path.join(root, "DejaVuSans-Bold.ttf"), 15)
            small = ImageFont.truetype(os.path.join(root, "DejaVuSans-Bold.ttf"), 13)
            break
    if font:
        d.text((60, 44), "SETTINGS", fill=(196, 200, 202, 255), font=font)
        d.line([(60, 70), (W - 60, 70)], fill=(120, 96, 120, 150), width=2)

    for (bx, by, bw, bh), (cx, cy, cw, ch, text) in layout.SETUP_BOXES:
        d.rounded_rectangle([bx - 3, by - 3, bx + bw + 2, by + bh + 2], radius=7,
                            fill=(12, 12, 12, 235))
        for i in range(bh):
            t = i / float(bh - 1)
            v = int(22 + 16 * t)
            d.line([(bx + 1, by + i), (bx + bw - 1, by + i)], fill=(v, v, v + 4, 255))
        d.rounded_rectangle([bx, by, bx + bw - 1, by + bh - 1], radius=5,
                            outline=(74, 74, 72, 170), width=1)
        if small:
            d.text((cx, cy), text, fill=(166, 170, 172, 255), font=small)
    im.convert("RGB").save(path)


def check_bounds():
    """Every entry's bounds must equal its strip's frame size. The firmware does not rescale,
    so a mismatch puts the picture somewhere other than where it was meant to go."""
    bad = []
    for c in layout.TABS[0]["controls"]:
        kind = c[0]
        if kind in ("vfd", "ann"):
            _, _, _, _, w, h = c
            name = "vfd_char.png" if kind == "vfd" else "vfd_ann.png"
            im = Image.open(os.path.join(OUT, name))
            if (im.width, im.height // 64) != (w, h):
                bad.append("%s frame %dx%d but bounds %dx%d" % (name, im.width, im.height // 64, w, h))
        elif kind in ("push", "pick", "latch"):
            w, h = c[4], c[5]
            im = Image.open(os.path.join(OUT, "lit_%dx%d.png" % (w, h)))
            if (im.width, im.height // 2) != (w, h):
                bad.append("lit_%dx%d frame mismatch" % (w, h))
    bg = Image.open(os.path.join(OUT, layout.BACKGROUND))
    if bg.size != (W, H):
        bad.append("background is %dx%d, the screen is %dx%d" % (bg.width, bg.height, W, H))
    if bad:
        raise SystemExit("bounds check failed:\n  " + "\n  ".join(bad))


def main():
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):
        if f.endswith(".png"):
            os.remove(os.path.join(OUT, f))

    background().save(os.path.join(OUT, layout.BACKGROUND))
    vfd_strip(os.path.join(OUT, "vfd_char.png"), layout.CHAR_W, layout.CHAR_H)
    vfd_strip(os.path.join(OUT, "vfd_ann.png"), layout.ANN_W, layout.ANN_H)
    dial_strip(os.path.join(OUT, "gotek_dial.png"), layout.GOTEK_DIAL[2], DIAL_FRAMES)
    led_strip(os.path.join(OUT, "led.png"), layout.LED_W, layout.LED_H)
    setup_background(os.path.join(OUT, "bg_setup.png"))
    help_background(os.path.join(OUT, "bg_help.png"))

    write_tui()                       # fills STRIPS as a side effect of building the defs
    for (w, h) in sorted(STRIPS):
        lit_strip(os.path.join(OUT, "lit_%dx%d.png" % (w, h)), w, h)
        clear_png(os.path.join(OUT, "clear_%dx%d.png" % (w, h)), w, h)
    write_qlinks()
    check_bounds()

    n = len([f for f in os.listdir(OUT) if f.endswith(".png")])
    size = sum(os.path.getsize(os.path.join(OUT, f)) for f in os.listdir(OUT))
    print("skin written: %d images, %.1f MB, %d components"
          % (n, size / 1e6, len(layout.TABS[0]["controls"]) + 1))


if __name__ == "__main__":
    main()
