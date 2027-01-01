# Trying the desktop on a PC

This runs the desktop's real drawing, windows and file code as a PC program, with a pretend screen, SD card, clock and buttons. It catches mistakes before anything goes on a DSi. It has no sound, camera, microphone or network, and starting a game only writes a line to the log, so those still need a DSi.

Needs Linux with gcc, Python 3 and Pillow.

```
tools/pc-test/build.sh /tmp/desk
python3 tools/pc-test/mkcard.py /tmp/card
printf 'wait 30\nicon DRIVES\nshot drives\n' | python3 tools/pc-test/run.py /tmp/desk /tmp/card /tmp/pictures
```

After moving code around, build the old and new versions and check that nothing changed:

```
python3 tools/pc-test/compare.py /tmp/old /tmp/new 40
```
