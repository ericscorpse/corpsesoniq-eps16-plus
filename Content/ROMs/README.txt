The EPS-16 Plus ROM and operating system are Ensoniq's and are not included.

Put three files in this folder:

  eps16plus-u28.bin   boot EPROM U28 (even bytes), 64 KiB
  eps16plus-u27.bin   boot EPROM U27 (odd bytes),  64 KiB
  os130.img           an OS floppy image

THE EPROM NAMES MATTER. One of these three pairs is looked for, in order:

  eps16plus-u28.bin + eps16plus-u27.bin      <- use this one
  u28.bin           + u27.bin
  eps_hi.bin        + eps_lo.bin

Anything else is not found, and the display reads NO ROM IN Content/ROMs.

The OS image is less fussy. The first file here whose name begins with "os" or contains
"eps" is taken as the boot floppy; failing that, the first disk-like file in the folder.
os130.img is the conventional name. Keep your own disks in Content/Disks/ instead - an
instrument image left loose in this folder can be picked up and booted by mistake.

The EPS has no operating system of its own. It loads one off a floppy every time it is
switched on, and so does this. Without the OS disk the machine boots to its ROM
diagnostic and nothing else.

These are the same files the stand-alone emulator uses. Copy them across.
