# VitaUAE HD: Guide

[Deutsch](ANLEITUNG.md) · [Overview](README.md)

## 1. What you need

- A PS Vita with HENkaku or Ensō, and "Enable Unsafe Homebrew" switched on in the HENkaku settings.
- [VitaShell](https://github.com/TheOfficialFloW/VitaShell) to install and copy files.
- **Kickstart ROMs** from your own Amiga or a package you bought. They are protected by copyright and
  therefore **not included**. No game starts without one.
- Your games, as floppy images, WHDLoad archives or hard disk images.

## 2. Installing

1. Copy `VitaUAE-HD.vpk` to the Vita: press SELECT in VitaShell and transfer it by USB or FTP.
2. Press × on the file in VitaShell and confirm the installation.
3. Start VitaUAE HD once. It creates all the folders.

Install updates over it the same way. Games, saved games and settings are kept.

## 3. What goes where?

Everything is in **`ux0:data/uae4arm/`**:

```
ux0:data/uae4arm/
├── kickstarts/   Kickstart ROMs
├── adf/          floppies and CDs
├── whdload/      WHDLoad games
├── hdf/          hard disk images
└── shared/       files to exchange with the Amiga
```

| What | Folder | File types |
|---|---|---|
| Kickstart ROMs | `kickstarts/` | `.rom`, `.bin` |
| Floppies | `adf/` | `.adf`, `.adz`, `.dms`, `.zip` |
| CDs | `adf/` | `.cue`, `.iso` |
| WHDLoad games | `whdload/` | `.lha`, `.zip` or unpacked folders |
| Hard disks | `hdf/` | `.hdf`, `.vhd` |

Subfolders are fine, up to three levels deep. CDs and CD32 games are not tested yet. If your games are somewhere else already, leave them there: open "Options" →
"Browse files" and add the folder to the library with □.

## 4. Kickstarts

These two are enough for almost everything:

| File | For |
|---|---|
| `kick13.rom` (Kickstart 1.3) | A500, which means most floppy games |
| `kick31.rom` (Kickstart 3.1 for the A1200) | A1200, AGA games, WHDLoad and hard disks |

- The emulator reads the version from the ROM itself. The file name is only for you.
- If you have the same version for several models, put the model into the name, such as `kick31_a4000.rom`.
- The file must be exactly 256 KB or 512 KB. Encrypted ROMs and packed files are not recognised.

## 5. Starting games

### Floppies

1. Copy the files to `adf/`.
2. Choose the game on the "Floppies" page and start it with ×.

Several disks become one game if they have the same name, are numbered and in the same folder, such as
`Game (Disk 1 of 2).adf` and `Game (Disk 2 of 2).adf`. Disk 2 is already in the second drive then.
Swap disks in the pause menu (SELECT + START).

Floppy games run on an A500. With `AGA` or `A1200` in the file name the emulator takes an A1200.

**Saved games:** Some games save to the floppy. That only works with unpacked `.adf` files and changes the
file itself, so keep a copy. `.adz`, `.dms` and `.zip` are write protected.

### WHDLoad

1. Copy the `.lha` or `.zip` files to `whdload/` without unpacking them.
2. WHDLoad itself is downloaded at the first start. The Vita needs Wi-Fi for that, once.

**The download fails?** Get the two files on a computer and copy them to `ux0:data/uae4arm/`. VitaUAE HD
then installs WHDLoad from there, without internet:

- [`WHDLoad_usr.lha`](https://whdload.de/whdload/WHDLoad_usr.lha) from whdload.de
- [`skick346.lha`](https://aminet.net/util/boot/skick346.lha) from aminet.net

**Updating:** "Options" → "WHDLoad" loads the latest version. Files you copied yourself come first, so
delete them before.

Some games also need `kick13.rom`. Saved games are in `ux0:data/uae4arm/WHDSaves/`.

### Hard disks and Workbench

- An image the Amiga can boot from goes to `hdf/` and appears on the "Hard disks" page.
- On the "Amiga" page you can put together your own Amiga and give it up to two images as DH0: and DH1:
- **Always leave such systems with SELECT + START → "Back to the library".** Then everything gets
  written. Closing the app with the PS button may lose the last few seconds.

### Exchanging files

The Amiga sees the contents of `shared/` as the drive `VITA:`, to read and write. This applies
to Amigas with a hard disk and those started without a game. Floppy games only get the drive if you set it in
their profile.

## 6. Controls

| Button | In a game |
|---|---|
| D-pad, left stick | Joystick |
| × | Fire |
| ○, △, □ | 2nd fire button, jump (up), autofire |
| Right stick, L, R | Mouse and its buttons |
| Touch screen | Mouse: stroke to move, tap to click, two fingers hold the right button |
| SELECT | Amiga keyboard on and off |
| SELECT + START | Pause menu: swap disks, picture size, show FPS, restart |

In the library L and R switch the pages, and △ opens the profile of a game.

## 7. Settings

- **For all games:** the "Options" page, including the language.
- **For one game:** △ in the library, such as the Amiga model, floppy speed, picture size and buttons.

## 8. More speed: 500 MHz (optional)

VitaUAE HD runs at 444 MHz, which is enough for most games. Demanding AGA games and demos benefit from
500 MHz. This needs the plugin [PSVshell](https://github.com/Electry/PSVshell):

1. Install PSVshell as described there and restart the Vita.
2. Start a game in VitaUAE HD.
3. Press SELECT + Up until the large menu appears.
4. Go to the CPU, switch to manual (blue) with × and choose 500 MHz with →.
5. Go to "save profile" and press ×. The profile is only for VitaUAE HD.

If the Amiga keyboard opens meanwhile, SELECT closes it again.

500 MHz use more battery and produce more heat. Overclocking is at your own risk.

## 9. If something does not work

| Problem | Solution |
|---|---|
| "Kickstart missing" | Copy a suitable ROM to `kickstarts/`, see section 4 |
| The game does not show up | Check folder and file type, see section 3, then restart VitaUAE HD |
| A game does not start or shows errors | Choose another Amiga in the profile (△). A500 games often fail on an A1200 |
| A floppy game hangs while loading | Set the floppy speed to "Original" |
| Too slow | Switch on "Show FPS". Full speed is 50, with NTSC 60. Then try section 8 |
| The keyboard types wrong characters | Set the Amiga keyboard to English on the "Options" page |
| WHDLoad is not downloaded | Check Wi-Fi, date and time, or copy the files yourself, see section 5 |

If that does not help, report it under "Issues" on GitHub. Say which game and which Amiga you used and
what happened. Please attach **no ROMs and no games**.

## 10. Backup

To make a backup, copy `ux0:data/uae4arm/` to your computer. It includes the settings (`conf/`) and the
saved games of WHDLoad (`WHDSaves/`).
