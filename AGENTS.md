# AGENTS.md

Instructions for anyone, human or agent, changing the snes9x libretro
core. Read the section that covers the code you touch before touching
it.

## Ground rules

- **C89 for new code.** A new source file is C89 that MSVC compiles:
  `/* */` comments, declarations at the top of a block.
- **No locks, no sleeps.** Threads hand work over through retro_atomic,
  SPSC rings and eventcount park/wake. No mutex, no spinning, no sleep
  or wall-clock poll: a thread waits on a real event.
- **Zero-copy.** Content is read in place where it already is - a
  mapping, a decoder's buffer - and lent rather than copied. Every copy
  on a data path is one to remove.
- **Nothing allocated during play.** Buffers are sized and allocated at
  load or on a resolution change, never per frame.
- **Self-contained build.** The core builds from this tree with no
  system development packages; what it needs is in the tree.
- **Every fix ships with its test**, which fails on the broken code and
  passes on the fix.
- **Both toolchains.** A change is built on Linux and cross-compiled for
  Windows with mingw-w64 before it goes in.

## libretro-common: RetroArch first

`libretro/libretro-common/` is a copy of RetroArch's `libretro-common/`
(https://github.com/libretro/RetroArch), file for file. No file there is
ever edited in this core.

- **Upstream first.** Anything the core needs changed in libretro-common
  - a fix, a new function, a new mode of an existing one - is made in
  RetroArch's `libretro-common/` first, as a patch against RetroArch,
  with its test under `libretro-common/samples/`. Once RetroArch has it,
  the core takes it by a resync. A core adaptation that is not a
  libretro-common change goes in the core's own files.
- **A resync is a copy, never a merge.** Every file here that RetroArch
  has is replaced by RetroArch's, so a change made only here is deleted
  by the next resync. Before one, compare the two: anything this copy has
  that RetroArch's lacks goes upstream first.
- **Bring in what the new files need.** A synced file that now needs
  another (a new source, a new header) brings it along, and the new
  source is added to every build that lists its neighbour: the
  Makefiles, the Android and CMake builds, the test scripts.
- **Follow moved declarations.** Where a function moved to another
  header, every call site includes the new one. A clean build of the
  core has no implicit-declaration warning: GCC 14 makes it an error, and
  older compilers cut the returned pointer to an int.

## Building

The core builds from `libretro/` (`make`, `make platform=win` for
mingw-w64). `SKIP_STDIO_REDEFINES` is defined for every build: the core
calls libretro-common's `rfopen`/`rfread` family by name and keeps
stdio's own `FILE`, so `file_stream_transforms.h` must not redefine it.

## Tests

Tests live in `tests/`, one C89 file each, and drive the built core
through the libretro API with content they generate themselves.
`make -C tests check` runs them; the Tests workflow does so on every
push and pull request, again against a core built with UBSan (any
undefined behaviour a test reaches fails it), and builds core and tests
with mingw-w64. A new
test is added to `TESTS` and to `check` in `tests/Makefile`.

A change to rendering, audio or timing is also checked with
snes9x2010's `tools/framehash.c`, which runs any libretro SNES core
headless: run it with the build before and after the change on the ROM
`tools/gen_framehash_rom.c` writes, and the two outputs must be
identical.
