# Licence and attribution

**This plugin is licensed GNU GPL v3** (see `LICENSE`), because it is a derivative work of
an emulator released under that licence. It is not MIT, unlike the other Corpsesoniq
plugins, and it cannot be: the GPL carries forward into anything built from it.

## What is whose

The emulator is **[dudumil/Ensoniq-EPS-16-Plus-Emulator](https://github.com/dudumil/Ensoniq-EPS-16-Plus-Emulator)**,
released under the GNU GPL v3. It is the overwhelming majority of this repository: the 68000
core, the ES5505 OTIS voice generator, the ES5510 ESP effects DSP, the DUART, the HD63450
DMA controller, the WD1772 floppy controller, the SCSI port, the Ensoniq disk-image formats
and the FB-2 Flash Bank. Roughly 53,000 of the 54,000 lines under `src/`.

What this project adds, and all it adds:

- `src/EPS16Plus.cpp` — about 770 lines wiring the emulator to Akai's MPC plugin host:
  parameters, the panel key path, the worker thread, the meters and lamps, the disk browser.
- `src/wd1772.cpp` — modified from dudumil's, for HFE image support and a fast seek mode.
- `skins/`, `skin-src/` — the MPC touchscreen panel, its layout and the generator that
  builds it.

Per GPL v3 §5(a), modified files carry a notice saying they were changed and when.

## Other licences inside the emulator

The ES5505 and ES5510 emulation derives from MAME, under BSD-3-Clause — copyright holders
Aaron Giles and Christian Brunschen. The full notice is in `LICENSES/BSD-3-Clause-MAME.txt`,
carried over from dudumil's repository. Musashi (the 68000 core, MIT, Karl Stenerud) keeps
its licence beside it in `src/LICENSE-Musashi.txt`. Berkeley SoftFloat 2b by John R. Hauser
retains its four-paragraph notice at the head of each of its files, which is what its terms
require.

Dependencies of dudumil's desktop builds — SDL2, the Steinberg VST3 SDK, VSTGUI, RtMidi,
RtAudio, the ASIO SDK and GNU FreeFont — are **not** compiled into this plugin and none of
their code is present here. The MPC plugin uses a hand-written VST2 interface.

## Ensoniq

No Ensoniq code is in this repository or in any release build. The EPS-16 Plus boot ROM and
operating system are Ensoniq's; the plugin loads them at run time from files you supply
yourself. They are never compiled in, never bundled and never committed. `Content/ROMs/` and
`Content/Disks/` ship with a README and nothing else.

"Ensoniq" and "EPS-16 Plus" are used only to say what this emulates.

## Artwork

The panel plate is Eric's own, AI-generated and then edited. Details in
`skin-src/art/ASSET-NOTES.txt`.
