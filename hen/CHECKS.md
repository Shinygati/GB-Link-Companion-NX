# Checking the Switch 2 port

The emulator core is unchanged C, but it runs on a new toolchain (libounce)
and on a new graphics stack (OpenGL ES 3.1). mGBA's own
rendering test suite, CInema (`cinema/`: 188 test ROMs and video logs with
reference frames), runs on the console and on a Mac. Each test's result on the
Switch 2 must match the Mac's result, failures included.

## Running it

Mac reference (from the top of the tree):

    cmake -S . -B build-mac-cinema -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release \
      -DBUILD_QT=OFF -DBUILD_SDL=OFF -DBUILD_CINEMA=ON -DBUILD_SHARED=OFF -DBUILD_STATIC=ON \
      -DBUILD_GL=OFF -DBUILD_GLES2=OFF -DBUILD_GLES3=ON -DUSE_FFMPEG=OFF -DUSE_LIBZIP=OFF \
      -DUSE_SQLITE3=OFF -DUSE_ELF=OFF -DUSE_LUA=OFF -DUSE_EPOXY=OFF -DUSE_DISCORD_RPC=OFF \
      -DUSE_EDITLINE=OFF -DENABLE_SCRIPTING=OFF
    make -C build-mac-cinema mgba-cinema
    build-mac-cinema/test/mgba-cinema -b cinema -v      > mac.txt      # software renderer
    build-mac-cinema/test/mgba-cinema -b cinema -v -g   > mac-gl.txt   # OpenGL renderer

Switch 2 (the tests are in the .nro's romfs; open the netloader in the
homebrew menu first, and give `nxlink` the console's address with `-a` if it
doesn't find it):

    src/platform/switch/build-hen.sh mgba-cinema.nro
    POSIXLY_CORRECT=1 nxlink -s build-hen/switch/mgba-cinema.nro -b romfs:/cinema -v      > switch2.txt
    POSIXLY_CORRECT=1 nxlink -s build-hen/switch/mgba-cinema.nro -b romfs:/cinema -v -g   > switch2-gl.txt

(`POSIXLY_CORRECT=1` makes `nxlink` pass everything after the file name on to the program.)

`nxlink` comes with devkitPro's tools. Compare with `hen/cinema-results.py`
(its header shows how).

`-g` runs the GBA tests on the OpenGL renderer, the
frontends' "hardware acceleration" option, and reads each frame back
(`cinema-switch.c` gives it an EGL context, `src/platform/test/cinema-gl-mac.c`
a CGL one). The GB tests always use the software renderer.

## Results, 2026-11-09

| Run                         | Mac              | Switch 2         |
|-----------------------------|------------------|------------------|
| software renderer           | 166 pass, 22 xfail | identical      |
| OpenGL renderer (`-g`)      | 164 pass, 22 xfail, 2 fail | identical |

The 22 xfails are GB accuracy tests that upstream expects to fail. The two
`-g` failures (`gba.blend.disabled-bg-semitrans-blend`, `gba.irq.keyirq`) are
OpenGL-renderer limitations: they fail the same way on Apple's GL.

## Not covered by CInema

Checked by playing:

- Display: 1080p docked and handheld, and docking/undocking while a game runs
  (the window crop the stock port relies on for 720p handheld isn't applied
  here, so `_setVideoMode` uses the whole window).
- GPU-accelerated renderer option in the app: plays and looks right.
- Save round trip with Emerald: an in-game save lands in the `.sav`, a save
  editor on the console reads and edits it, and the game (booted with
  "Autoload state" off, or after "Reset game") shows the edit. With "Autoload
  state" on (the default), mGBA resumes from its exit snapshot instead, which
  hides `.sav` edits until a reset, and a later in-game save overwrites them.
- Frame upload: software-rendered frames upload from a CPU buffer, not a PBO.
  The PBO path ran out of memory after about a minute; the CPU path has run
  for several minutes of play.
- Input, file browser, savestates (`.ss0` written), config (`sdmc:/mGBA/config.ini`).

- Sound: plays handheld through `audout`. `audioAvailable` stays as a guard:
  if `audoutInitialize` fails, mGBA runs silently instead of hanging on
  audout.

Still to check: sound when docked (none through the one monitor tried, which
may not play HDMI audio; compare with another game docked), HOME/sleep and
resume, a long session.
