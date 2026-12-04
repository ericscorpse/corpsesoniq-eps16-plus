The EPS-16 Plus ROM and operating system are Ensoniq's and are not included.

Put three files in this folder:

  eps16plus-u28.bin   boot EPROM U28 (even bytes)
  eps16plus-u27.bin   boot EPROM U27 (odd bytes)
  os130.img           an OS floppy image

Any .img in this folder is taken as the OS disk, so the name does not matter; if there
is more than one, the first in alphabetical order is used. The EPS has no operating
system of its own - it loads one off a floppy every time it is switched on, and so does
this. Without the OS disk the machine boots to its ROM diagnostic and nothing else.

These are the same files the stand-alone emulator uses. Copy them across.
