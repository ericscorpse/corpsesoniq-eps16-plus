# EPS16 Plus for Akai MPC

An Ensoniq EPS-16 Plus running inside an Akai MPC standalone. Not a sample player that sounds
like one — the whole machine: a 68000 executing Ensoniq's real operating system out of the real
boot EPROMs, the ES5505 OTIS playing the voices, the ES5510 ESP doing the effects, the DUART,
the WD1772 floppy controller and the SCSI port.

![The panel loading an instrument bank off the emulated Gotek](docs/screenshot.png)

## Credit where it is due

**The emulator is [dudumil/Ensoniq-EPS-16-Plus-Emulator](https://github.com/dudumil/Ensoniq-EPS-16-Plus-Emulator)**,
and it is almost all of this repository — about 53,000 of the 54,000 lines under `src/`. If you
want an EPS-16 Plus on a desktop, go there; it has sampling, MIDI, SCSI, the FB-2 Flash Bank and
a great deal more polish than this does.

What this project adds is the MPC: a 770-line wrapper onto Akai's plugin host, and a touchscreen
front panel built for it.

**This plugin is GNU GPL v3 (GPL-3.0-only)**, because the emulator is. See `NOTICE.md`.

## What you have to supply

The ROM and the operating system are Ensoniq's. They are not here and will not be.

```
Content/ROMs/eps16plus-u28.bin     boot EPROM U28 (even bytes), 64 KiB
Content/ROMs/eps16plus-u27.bin     boot EPROM U27 (odd bytes),  64 KiB
Content/ROMs/os130.img             an OS floppy image
Content/Disks/                     your own disks: .img, .hfe, .eda, .ede
                                   and single files: .efe, .efa, .efs, .efq
```

**The EPROM filenames matter.** The loader looks for one of three pairs, in this order:
`eps16plus-u28.bin` + `eps16plus-u27.bin`, or `u28.bin` + `u27.bin`, or `eps_hi.bin` +
`eps_lo.bin`. Anything else is not found and the display reads `NO ROM IN Content/ROMs`. Use
the first pair unless you have a reason not to.

The OS image is less fussy: the first file in `Content/ROMs/` whose name begins with `os` or
contains `eps` is taken as the boot floppy, falling back to the first disk-like file in the
folder. `os130.img` is the conventional name and the one to use. Keep everything else in
`Content/Disks/` — an instrument image left loose in `ROMs/` can be picked up and booted.

They are the same files the stand-alone emulator uses; copy them across. The EPS has no
operating system of its own — it loads one off a floppy every time it is switched on. So does
this, which is why it is silent without one.

## MIDI: set to POLY for you

The EPS boots in MULTI, where instruments 1 to 8 listen on MIDI channels 9 to 16, so pads sent on
channel 1 play nothing. Once the operating system is up, the plugin changes `MIDI IN MODE` to
`POLY` by itself: you will see it step through the pages for about three seconds, and your own
button presses wait until it is done. Then the pads, on channel 1, play whichever instrument is
selected. It does this on every boot, because the machine forgets the setting when it is switched
off.

It leaves the machine in MULTI if **MIDI Ch** on the SETUP tab is set to anything from 2 to 16.

To change it by hand: **EDIT** → **SYSTEM-MIDI** → **RIGHT ARROW** until the display reads
`MIDI IN MODE=` → **UP** or **DOWN ARROW**.

## The panel

Three tabs. **PANEL** is the machine. **SETUP** holds the few settings the hardware has no
knob for, such as sound memory and the MIDI channel. **HELP** is a single page of text: which
ROM files go where, how MIDI is set, and what is not implemented.

One page for the machine itself, because on the real one everything is in reach at once. The twenty-two character
display runs across the top, drawn as the fifteen-segment glyphs the hardware uses, from the
EPS's own segment table — annunciators on the upper row, characters on the lower, the way the
rack has it.

Below it: the numeric keypad and its parameter legends, LOAD / CMD / EDIT / INST / SEQ-SONG /
SYSTEM-MIDI / EFFECTS, the eight instrument buttons, the cursor keys, NO-CANCEL and YES-ENTER,
the sequencer transport and Patch Select.

**The LEDs above the instrument buttons are live** — dark for an empty track, amber for loaded,
red for selected, read straight out of the panel indicator bank the way the real lamps are.

**RECORD latches.** Arm it, then press PLAY, which is how you record a sequence on the hardware.
STOP clears the latch.

**The Gotek is a disk browser.** Turn the Q-Link under the dial to step through the images in
`Content/Disks/`; the OLED shows the name and index of the one you are on. Press the MPC's data
wheel to load it, or use the LOAD and EJECT buttons. One detent, one disk.

**Single Ensoniq files load too.** Pick an `.efe` and press LOAD: the plugin copies it onto a
fresh floppy image and puts that in the drive. Then answer YES and press an instrument button, as
with any disk. That floppy is temporary, so anything you save to it is lost; save to a disk image
instead.

A second **SETUP** page holds what you set once and forget: wave RAM, master volume, the data
slider, MIDI channel, power, SCSI and the machine's status line.

Q-Links drive the four cursor keys and the Gotek dial.

Everything on the MPC's own front panel stays the MPC's — none of its hardware buttons reach a
plugin. The pads and any MIDI on the track go straight into the DUART, which is where a real EPS
gets its MIDI, so the pads' polyphonic aftertouch arrives as polyphonic aftertouch.

## Wave RAM

2 MB, which is the real machine's maximum and also the emulator's ceiling: the wave address is
masked to 21 bits, so a larger setting would allocate memory the sampler could never reach.

## What it costs

A 10 MHz 68000 measured at 7% of one core on an MPC One (145 M 68000-cycles/s), before the voice
engine, the ESP and the disk. There is room.

## How it is wired

The machine runs inside the audio callback, which is where it belongs — it has to make samples in
step with everything else. Anything that touches a file (booting, changing a disk) happens on a
worker thread behind a mutex that the audio thread only ever `try_lock`s, so a slow card can cost
one block of silence but can never stall the audio.

The display is copied into parameters twenty times a second. The MPC re-reads the parameters on
the open page at about that rate, which is what makes the display live.

A detail worth knowing if you build anything similar: writing a parameter is not enough to move
anything on screen. The MPC draws from its own copy of the value, so the plugin has to tell the
host the value changed. A button the plugin releases itself — LOAD, EJECT, the RECORD latch —
stays drawn held down for ever otherwise, and because the widget sets rather than toggles, the
host then stops sending presses at all.

## State of it

Running on hardware: MPC One, both Gen 1 (32-bit) and Gen 2 (64-bit), version 1.5.1. It boots,
sets MIDI to POLY, loads disks and single `.efe` files off the emulated Gotek, sequences and
records.

### Sampling does not work

This is the one significant thing the desktop emulator does that this cannot, and it is worth
being plain about: **you cannot sample into it.**

The limitation is Akai's plugin host, not dudumil's emulator. The host gives an instrument
plugin no input channels — the host contract specifies zero inputs, or two that are silenced —
so when the EPS asks for audio to sample there is nothing on the wire. The emulator's sampling
code is present and works; it is simply never handed any signal.

An effect-slot build would get real inputs, since effects are given two, and that is the
honest route to sampling on an MPC. It has not been built yet.

## Requirements

MPC OS 3.10.1 or later, with External plugin support enabled:
Preferences → Enhancements (Beta) → Enable Enhancements and External Plugin Support.

## Building it yourself

The complete source of the released binary is in this repository. Two steps, and no part of
either needs anything that is not here or freely available.

**The plugin.** It is built with Akai's MPC Plugin Builder SDK. Drop this repository in as a
project folder and build it:

```
<sdk>/plugins/EPS16 Plus/     <- this repository
python3 tools/build.py "plugins/EPS16 Plus"
```

That compiles `src/` for arm32 and arm64 and assembles
`Corpsesoniq - VST - EPS16 Plus/`, which is the folder the MPC loads. `Content/.packageignore`
keeps the ROM and OS images out of the build, which is why the release zips contain neither.

**The skin.** `skins/` is generated, not hand-written, and is regenerated from the sources in
`skin-src/`:

```
python3 skin-src/make_skin.py      # writes skins/TUI.json, Q-Links.json and the PNGs
python3 skin-src/preview.py        # renders the panel offline, to check it before a device
```

`make_skin.py` needs Pillow and reads `build/params.json`, so build the plugin first.

The emulator underneath is dudumil's and is unmodified here except for `src/wd1772.cpp`;
building it as a desktop application instead is documented in
[its own repository](https://github.com/dudumil/Ensoniq-EPS-16-Plus-Emulator).

## Licence

GNU GPL v3. The emulator core is dudumil's under the same licence; the ES5505 and ES5510
emulation derives from MAME under BSD-3-Clause; Musashi is MIT; Berkeley SoftFloat carries its
own notice. Full detail in `NOTICE.md`, licence texts in `LICENSE` and `LICENSES/`.
