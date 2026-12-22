#!/usr/bin/env python3
"""The EPS-16 Plus front panel, on one page.

This replaces the three-page split (PANEL / EDIT / DISK). That split existed because the old
generated artwork could not hold the whole machine at 1280x628; the painted background can, so
every button is now where it is on the real front panel and nothing is a page away.

Every rectangle below was measured off art/bg_eps.png rather than estimated, by overlaying a
20-pixel grid on it and reading the button edges. The buttons are painted into the background,
so a control here is an invisible hit target plus a lit overlay for the pressed state - nothing
in this file draws a button.

Q-Links, per the brief: the four arrows, and the Gotek's dial. Everything else is touch. That
is two banks of the sixteen; the rest stay unassigned rather than being filled for the sake of
it, because an unassigned knob does nothing and a wrongly assigned one is a trap.
"""

W, H = 1280, 628

BACKGROUND = "bg_eps.png"

# ---------------------------------------------------------------------------- the display
# The black window in the artwork, measured as the one large pure-black region.
DISP = (297, 95, 677, 160)
COLS = 22

CHAR_W, CHAR_H = 29, 86         # one character of the twenty-two across the top
ANN_W, ANN_H = 29, 42           # the annunciator line under it
# On the hardware the annunciator line runs along the top and the twenty-two large characters
# sit under it. Measured against Eric's own EPS-16 Plus.
ANN_Y = 105
CHAR_Y = 155
CELL_PITCH = (DISP[2] - 8) / float(COLS)      # 30.4, spread across the window
CELL_X0 = DISP[0] + 4


def cells(c):
    for i in range(COLS):
        x = int(round(CELL_X0 + i * CELL_PITCH))
        c.append(("ann", "Ann %d" % i, x, ANN_Y, ANN_W, ANN_H))
    for i in range(COLS):
        x = int(round(CELL_X0 + i * CELL_PITCH))
        c.append(("vfd", "Char %d" % i, x, CHAR_Y, CHAR_W, CHAR_H))


# ---------------------------------------------------------------------------- panel buttons
# (parameter name, x, y, w, h). Parameter names must match the plugin's own.
KEYPAD_X = (21, 91, 160)
KEYPAD_Y = (64, 154, 244, 333)
KEYPAD_W, KEYPAD_H = 66, 33
KEYPAD = [["ENV 1", "ENV 2", "ENV 3"],
          ["PITCH", "FILTER", "AMP"],
          ["LFO", "WAVE", "LAYER"],
          ["SAMPLE", "TRACK", "EFFECT"]]

MENU_Y, MENU_W, MENU_H = 331, 68, 43
MENU_LEFT = [("LOAD", 362), ("CMD", 432), ("EDIT", 501)]
MENU_RIGHT = [("INST", 635), ("SEQ", 705), ("SYSTEM", 775), ("EFFECTS", 845)]

INST_X0, INST_PITCH = 364, 68.3
INST_Y, INST_W, INST_H = 462, 67, 46
LED_Y, LED_W, LED_H = 426, 16, 14
LED_DX = 24                     # from the button's left edge, measured off the artwork
LED_FRAMES = 4                  # off / selected / loaded / both

TRANSPORT_Y, TRANSPORT_W, TRANSPORT_H = 64, 68, 33
TRANSPORT = [("REC", 1046), ("STOP", 1116), ("PLAY", 1186)]
LATCHING = ("REC",)      # stays down once tapped; the plugin holds the key and STOP clears it

ARROW_W, ARROW_H = 70, 46
ARROWS = [("UP", 1116, 242), ("LEFT", 1046, 330), ("DOWN", 1116, 330), ("RIGHT", 1186, 330)]

YESNO_W, YESNO_H = 70, 48
YESNO = [("NO", 1046, 462), ("YES", 1184, 462)]

# Two momentary buttons against a three-way parameter: left and right pick a side, and the
# plugin's own default is the middle. Nothing here can return it to the middle, which matches
# the hardware, where these are held rather than latched.
PATCH = [("Patch", 21, 463, 68, 47, 0), ("Patch", 158, 463, 69, 47, 2)]

# ---------------------------------------------------------------------------- the Gotek
# Added to the artwork as the disk browser. The dial selects the image, the screen shows its
# name, and the two small buttons either side of it load and eject.
GOTEK_SCREEN = (947, 529, 123, 67)
# The lit area inside the screen bezel, which make_skin clears of the photographed text.
GOTEK_TEXT_X = (951, 1067)
GOTEK_SCREEN_INNER = (534, 593)
# Lined up with where the artwork's own two lines of text sat, which make_skin paints out so
# the live values are not printed on top of the baked ones.
GOTEK_NAME = (950, 548, 118, 26)        # line one: the image name, from the "Image" parameter
GOTEK_INDEX = (950, 574, 118, 20)       # line two: which image of how many
GOTEK_DIAL = (1215, 550, 56, 56)
GOTEK_EJECT = (1157, 569, 18, 18)
GOTEK_INSERT = (1183, 568, 18, 18)

# The Gotek's own two buttons are eighteen pixels across - right for the photograph, useless as
# a touch target. These two are drawn into the empty band under the track numbers, beside the
# drive, and do the same job at a size you can hit. Both sets stay live.
# Taken from the photographed LOAD button rather than drawn: a hand-drawn face sits wrong
# against the panel however carefully it is shaded, and reads as a button that is lit.
# The instrument buttons, which is what these are meant to feel like - and they are darker
# than the LOAD button in the photograph, which read as lit when copied.
DISK_BTN_W, DISK_BTN_H, DISK_BTN_Y = 67, 46, 558
BUTTON_SOURCE = (364, 462, 67, 46)
INSERT_BTN = (722, DISK_BTN_Y, DISK_BTN_W, DISK_BTN_H)
EJECT_BTN = (812, DISK_BTN_Y, DISK_BTN_W, DISK_BTN_H)
DRAWN_BUTTONS = ((INSERT_BTN, "LOAD"), (EJECT_BTN, "EJECT"))

# The painted lamps, cleared so the live ones are not drawn on top of lit artwork.
# The painted lamp glows well past the lens itself - measured as x-7..x+9 and y-3..y+20 around
# it - so the patch has to be wider than the lamp or a ring of it survives.
LED_CLEAR = [(int(round(INST_X0 + i * INST_PITCH)) + LED_DX - 9, LED_Y - 5, LED_W + 19, LED_H + 24)
             for i in range(8)]
LED_CLEAR_DONOR = (450, 460)    # rows of clean panel below the glow

# Sound memory. The machine tops out at 2 MB - wave_index masks the address to 0x1fffff, so
# the "4 MB" setting allocates memory the 68000 cannot reach. It lives on the panel because a
# project saved with 1 MB had no way back once the three-page skin went away.
# Beside the box, not above it: above is the row of track numbers.
DRAWN_BOXES = ()

# Only these take hardware focus. Everything else is a plain tap: a focus ring left sitting on
# LOAD after it has fired reads as a button stuck down, which is exactly how it looked.
FOCUSABLE = ("UP", "DOWN", "LEFT", "RIGHT", "Disk")


def controls():
    c = []
    cells(c)

    for r, row in enumerate(KEYPAD):
        for col, name in enumerate(row):
            c.append(("push", name, KEYPAD_X[col], KEYPAD_Y[r], KEYPAD_W, KEYPAD_H))

    for name, x in MENU_LEFT + MENU_RIGHT:
        c.append(("push", name, x, MENU_Y, MENU_W, MENU_H))

    # The lamps are driven by the machine, not by the touch. The panel protocol carries an
    # indicator bank - red "loaded" and yellow "selected" per instrument - so these show what
    # the real lamps would show. The painted ones are cleared off the background first.
    for i in range(8):
        x = int(round(INST_X0 + i * INST_PITCH))
        c.append(("push", str(i + 1), x, INST_Y, INST_W, INST_H))
        c.append(("led", "LED %d" % (i + 1), x + LED_DX, LED_Y, LED_W, LED_H))

    for name, x in TRANSPORT:
        kind = "latch" if name in LATCHING else "push"
        c.append((kind, name, x, TRANSPORT_Y, TRANSPORT_W, TRANSPORT_H))

    for name, x, y in ARROWS:
        c.append(("push", name, x, y, ARROW_W, ARROW_H))

    for name, x, y in YESNO:
        c.append(("push", name, x, y, YESNO_W, YESNO_H))

    for name, x, y, w, h, val in PATCH:
        c.append(("pick", name, x, y, w, h, val))

    c.append(("label", "Image", GOTEK_NAME[0], GOTEK_NAME[1], GOTEK_NAME[2], GOTEK_NAME[3], 21))
    c.append(("label", "Disk", GOTEK_INDEX[0], GOTEK_INDEX[1], GOTEK_INDEX[2], GOTEK_INDEX[3], 15))
    c.append(("dial", "Disk") + GOTEK_DIAL)
    # Insert and Eject get one widget each, the real button. The little icons on the Gotek face
    # used to be bound to the same two handles, which put two button groups on one parameter -
    # a second claimant on the value the MPC draws the lit frame from. One widget per handle,
    # like every other button on the panel.
    c.append(("push", "Insert") + INSERT_BTN)
    c.append(("push", "Eject") + EJECT_BTN)
    return c


# One tab. The Q-Link rectangles are the regions the yellow focus box is drawn around: the
# arrow cluster, and the Gotek.
ARROW_RECT = (1036, 232, 220, 154)
GOTEK_RECT = (930, 520, 348, 104)

# The data wheel moves a plain integer by a fraction of its range per detent, which with
# thirty-two images took several clicks to get to the next one. Giving the parameter a list of
# names makes the MPC step it one entry at a time, which is what the old skin did.
STEP_NAMES = {"Disk": [str(v) for v in range(32)]}

# ---------------------------------------------------------------------- the second page
# Everything that is a setting rather than a front-panel control. These were on the old three
# page skin and the single-page rebuild dropped them; the machine has no knobs for them, so
# they belong on their own page rather than squeezed into the photograph.
SETUP_ROWS = [
    ("Wave RAM", "Sound memory. 2 MB is the machine's ceiling."),
    ("Volume",   "Output level."),
    ("Data",     "The data entry control."),
    ("MIDI Ch",  "Force incoming MIDI onto one channel."),
    ("Power",    "Boots and halts the machine."),
    ("SCSI",     "Whether the SCSI board is fitted."),
    ("Status",   "What the plugin is doing."),
]
SETUP_X, SETUP_W, SETUP_H = 300, 300, 46
SETUP_Y0, SETUP_PITCH = 96, 62
SETUP_CAPTION_X, SETUP_CAPTION_W = 60, 228


def setup_controls():
    c = []
    for i, (name, _why) in enumerate(SETUP_ROWS):
        y = SETUP_Y0 + i * SETUP_PITCH
        c.append(("text", name, SETUP_X, y, SETUP_W, SETUP_H, 22))
    return c


SETUP_BOXES = [((SETUP_X, SETUP_Y0 + i * SETUP_PITCH, SETUP_W, SETUP_H),
                (SETUP_CAPTION_X, SETUP_Y0 + i * SETUP_PITCH + 14, SETUP_CAPTION_W, 18, name.upper()))
               for i, (name, _w) in enumerate(SETUP_ROWS)]

TABS = [{
    "name": "PANEL",
    "fn": 0,
    "controls": controls(),
    # (rectangle, the four parameters that bank puts on the sixteen knobs)
    "banks": [(ARROW_RECT, ["UP", "DOWN", "LEFT", "RIGHT"]),
              (GOTEK_RECT, ["Disk", None, None, None])],
    # Pushing the data wheel while the Gotek dial has focus loads the selected image, so the
    # whole browse-and-load gesture is one knob and one press without leaving the hardware.
    "wheel_press": ("Disk", "Insert"),
}, {
    "name": "SETUP",
    "fn": 1,
    "background": "bg_setup.png",
    "controls": setup_controls(),
    "banks": [((SETUP_X - 20, SETUP_Y0 - 10, SETUP_W + 40, SETUP_PITCH * 4),
               [n for n, _ in SETUP_ROWS[:4]]),
              ((SETUP_X - 20, SETUP_Y0 + SETUP_PITCH * 4 - 10, SETUP_W + 40, SETUP_PITCH * 3),
               [n for n, _ in SETUP_ROWS[4:]] + [None])],
    "boxes": SETUP_BOXES,
}, {
    # Everything a first-time user has to be told, on the device, because the two things that
    # stop them are both invisible from the panel: the ROMs are missing, or the machine booted
    # fine and is simply not listening to the pads. Someone opened an issue for the second one
    # having got the first one right, which is exactly the case a README on GitHub does not
    # reach. No controls and no Q-Links: the page is the text.
    "name": "HELP",
    "fn": 2,
    "background": "bg_help.png",
    "controls": [],
    "banks": [],
}]

# The help page, as (heading, [line, ...]). Kept here rather than in the generator so the words
# sit beside the layout they have to fit, and taken from the shipped README so the two cannot
# drift apart.
HELP_SECTIONS = [
    ("ROM FILES", [
        "Three files go in the plugin's  Content/ROMs  folder:",
        "    eps16plus-u28.bin      boot EPROM U28 (even bytes), 64 KiB",
        "    eps16plus-u27.bin      boot EPROM U27 (odd bytes), 64 KiB",
        "    os130.img              an OS floppy image",
        "Keep instrument disks in  Content/Disks.  One left loose in ROMs can be booted",
        "instead of the OS. Single files (.efe) go in  Content/Disks  too.",
    ]),
    ("MIDI IS SET TO POLY FOR YOU", [
        "After booting, the plugin steps to  MIDI IN MODE  and sets it to  POLY.  Let it",
        "finish (about three seconds). Pads on channel 1 then play the selected instrument.",
        "    To change it:  EDIT,  SYSTEM-MIDI,  RIGHT ARROW to  MIDI IN MODE=,  UP or DOWN",
        "    If  MIDI Ch  on the SETUP tab is 2 to 16, the machine is left in MULTI.",
    ]),
    ("SAMPLING DOES NOT WORK", [
        "A limit of the Akai plugin SDK rather than the emulator: an instrument plugin is",
        "given no audio input, so there is nothing on the wire when the EPS asks for it.",
    ]),
]
