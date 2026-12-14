# VitaUAE HD

![VitaUAE HD](vita/sce_sys/pic0.png)

A classic Amiga emulator for the PS Vita, from A500 games to a Workbench in the
Vita's full resolution with internet access. It is a port of
[uae4arm-rpi](https://github.com/Chips-fr/uae4arm-rpi), with a frontend written for the Vita.

**New here? Read the [guide](GUIDE.md)** (auf Deutsch: **[Anleitung](ANLEITUNG.md)**): installation, where to put
Kickstarts, floppies and hard disks, controls, and 500 MHz for demanding games.

**Beta.** Tested so far with a number of floppy games and an AmigaOS 3.2.3 hard disk
installation, an OS 3.9 `.hdf` and three WHDLoad games. CD32 games are not tested yet.

## Features

- **Your own Amigas**: 68000 to 68040, FPU, OCS/ECS/AGA, all kinds of RAM, Kickstart 1.2 to 3.2,
  graphics card, network and hard disks, with presets for A500, A1200 and A4000
- **JIT** for a fast 68030 or 68040 with FPU (needs Kickstart 2.0 or later,
  because older ones do not announce newly loaded code)
- **RTG graphics** through Picasso96, up to 1280x720, 960x544 without scaling, at 60 Hz
- **Memory**: 64 MB Zorro III RAM and 16 MB of graphics memory work
- **Networking** through a built-in `bsdsocket.library`, no Amiga TCP stack needed
- **Hard disks** larger than 4 GB, raw or as dynamic VHD files that only take the space in use
- **Game library** with pictures, recently played games and grouped multi-disk games
- **WHDLoad games** start directly from `.lha` or `.zip` archives or unpacked folders
- **A folder of the Vita as a drive** on the Amiga, for reading and writing
- **Full height**: the border around the picture is cut off automatically, SELECT + START changes the picture size and shows the frame rate
- **A profile for each game**: its Amiga, floppy speed, picture size, buttons
- **Pause menu** with disk swapping; disk 2 is put into DF1: automatically

The menus are in German and English.

## Screenshots

| | |
|---|---|
| ![Workbench at 960x544](vita/screenshots/workbench.png) Workbench at 960x544 | ![Game library](vita/screenshots/library.png) Game library |
| ![Amiga editor](vita/screenshots/amiga.png) Your own Amiga | ![Settings](vita/screenshots/settings.png) Settings |
| ![Pause menu](vita/screenshots/pause-menu.png) Pause menu | ![SysInfo](vita/screenshots/sysinfo.png) SysInfo: 1.9 times an A4000 with 68040/25 |

## Installation

You need a Vita with HENkaku/Ensō and "Enable Unsafe Homebrew" switched on.

1. Get `VitaUAE-HD.vpk` from the [releases](../../releases) or build it (see below), and install it with VitaShell.
2. Start it once. It creates these folders in `ux0:data/uae4arm/`:

| Folder | For |
|---|---|
| `kickstarts/` | Your Kickstart ROMs, e.g. `kick12.rom`, `kick13.rom`, `kick20.rom`, `kick31.rom`, `kick32.rom`. **None are included.** |
| `adf/` | Floppy disks (`.adf`, `.adz`, `.dms`, `.zip`) and CDs (`.cue`, `.iso`) |
| `whdload/` | WHDLoad games (`.lha`, `.zip` or unpacked folders) |
| `hdf/` | Hard disk images (`.hdf`, `.vhd`) |
| `shared/` | Files for the Amiga, see below |

The version of a Kickstart is read from the ROM itself, the name only helps you. If there are
several for the same version, put the model into the name (`kick31_a4000.rom`). Games and
Kickstarts of uae4all2 in `ux0:data/uae4all/` are found too, and other folders can be added on
the "Options" page under "Browse files".

CD32 and CDTV need their ROMs as `kick40060.CD32` and `kick40060.CD32.ext`, or `kick13.rom` and `kick34005.CDTV`.

## Amigas

The "Amiga" page has these presets. Triangle changes one and saves it as your own.

| Preset | CPU | Chipset | Memory |
|---|---|---|---|
| A500, 1 MB | 68000 | OCS | 512 KB chip, 512 KB slow |
| A500, 1 MB + 4 MB Fast | 68000 | ECS Agnus | 4 MB fast as well |
| A1200, 2 MB + 8 MB Fast | 68020 | AGA | 2 MB chip, 8 MB fast |
| A1200 Turbo | 68030, JIT | AGA | 2 MB chip, 72 MB fast |
| A4000, 2 MB + 16 MB Fast | 68040, JIT | AGA | 2 MB chip, 16 MB fast |

Floppy games get an A500 and everything else an A1200, unless you choose another Amiga under
"Options" or in the game's profile.

## WHDLoad games

WHDLoad is not part of this program. When you start the first game, or under "Options", it is
loaded from [whdload.de](https://whdload.de), together with the Kickstart relocation tables
from [Aminet](https://aminet.net/package/util/boot/skick346).

- The Kickstarts some games ask for are taken from your `kickstarts/` folder.
- Saved games are kept in `ux0:data/uae4arm/WHDSaves/`.
- "WHDLoad-Menü" in the profile shows WHDLoad's start window with the game's options.
- When you quit a game with its quit key, you are back in the library.
- Your own `WHDLoad.prefs` and `WHDLoad.key` can be placed next to the Kickstarts.

## Sharing files with the Vita

Amigas with a hard disk, and those started without a game, have a drive `VITA:` with the
contents of `ux0:data/uae4arm/shared/`. "Vita-Ordner" in the options or in a profile selects
another folder or none. Floppy games only get the drive if their own profile says so.

## Controls

| In a game | |
|---|---|
| D-pad, left stick | Joystick |
| Cross | Fire |
| Circle, Triangle, Square | 2nd fire, jump (up), autofire; can be changed in the profile |
| Right stick, L, R | Mouse and its buttons |
| Touch screen | Mouse as on a touchpad: stroke to move, tap to click, tap and hold to drag, two fingers hold the right button; can be switched off |
| SELECT | Amiga keyboard: touch the keys, or move with the D-pad and press ×; Shift, Ctrl, Alt and the Amiga keys stay down for the next key |
| SELECT + START | Pause menu |

The menus are in German or English, and the Amiga keyboard has German or English labels. Both follow the
language of the Vita and can be changed on the "Options" page.

In the library, Triangle opens a game's profile and L/R switch the pages.

Leave a hard disk system through the pause menu: it waits until the Amiga has written
everything. Closing the app with the PS button may lose the last few seconds.

## A Workbench with RTG and internet

Set this up on the "Amiga" page: a fast CPU, Zorro III RAM, a graphics card, network and your
image as DH0:. Instead you can put a `.uae` configuration into `ux0:data/uae4arm/`, it shows up in the library. The
lines that matter:

```
kickstart_rom_file=ux0:data/uae4arm/hd/kick.rom
chipset=aga
chipset_compatible=A1200
chipmem_size=4
cpu_model=68030
fpu_model=68882
cpu_24bit_addressing=false
cpu_compatible=false
cpu_speed=max
cachesize=8192
z3mem_size=64
gfxcard_size=16
gfxcard_type=ZorroIII
bsdsocket_emu=true
hardfile2=rw,DH0:ux0:data/uae4arm/hd/system.vhd,0,0,0,512,0,,uae0
```

For RTG, install Picasso96 in the Amiga with the `uaegfx` monitor driver, but without
`LIBS:Picasso96/uaegfx.card`: the emulator provides it. `vita/tools/raw2vhd.py` turns a
raw disk image into a dynamic VHD.

## Building

Requires [VitaSDK](https://vitasdk.org) in `$VITASDK` or `~/vitasdk`, and CMake.

```
vita/build.sh
```

The result is `vita/build/VitaUAE-HD.vpk`. The Vita code is in `vita/`; changes to the
emulator itself are mostly marked with `__vita__`. The original documentation is in
[README-uae4arm.md](README-uae4arm.md).

## Credits and license

Built on the work of many people: Bernd Schmidt and the UAE authors, Toni Wilen (WinUAE),
Chips (uae4arm) and the contributors to uae4arm-rpi and its libretro version.

This is a changed version of uae4arm-rpi, based on its state of
[6 September 2026](https://github.com/Chips-fr/uae4arm-rpi/commit/fc1cb90afd6b5c6d9bb933d111c4c99c90f37688)
and changed by radi7777 until December 2026, with the help of AI (Claude Code). The history and the authors of
the original are there.

GNU General Public License version 2, see [COPYING](COPYING). Parts from other projects
keep the licenses stated in their files. `.ipf` disk images are not supported, because the library for
them (capsimg) has a license of its own and is not included. `vita/certs/cacert.pem`
is Mozilla's list of certificate authorities (MPL 2.0). `vita/mbedtls/` is
[Mbed TLS](https://github.com/Mbed-TLS/mbedtls), used under the GPL, for the download of WHDLoad. WHDLoad is
copyright by Bert Jahn and not included. Amiga is a trademark of its owner; this
project is not affiliated with it or with Sony.
