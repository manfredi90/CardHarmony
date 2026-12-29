# CardHarmony

A universal infrared remote for the **[M5Stack Cardputer ADV](https://docs.m5stack.com/en/core/Cardputer-Adv)**, made in the spirit of the Logitech Harmony remotes: activities that switch a whole set of devices on and off, pages of screen buttons that send a sequence of commands, and a large database of devices, all of it offline on the microSD card.

> **Unofficial, and made with AI.** CardHarmony is a hobby project, not affiliated with Logitech or M5Stack. This project was made with the help of AI. The code was written together with Claude.

![Home, an activity, the database and a device being tried](docs/screens.png)

- **Activities**: one key starts an activity, which switches on the devices it needs and switches off the others. The remote remembers which devices are on, so a power toggle is never sent twice; **Device states**, first in the activity's command list, fixes it when the remote and the room disagree.
- **Screen buttons**: four buttons per page (`W` `E` / `A` `S`), each sending one command or a whole sequence ("switch the matrix to input 7, then outputs 1, 2, 4 and 5").
- **Devices**: every device has its own keys and pages. A device without its own key map gets the keys by command name (`VolumeUp`, `Mute`, `1`...), and all its commands as pages.
- **Logitech Harmony database**: browse about 7,000 brands and 260,000 models, try a device's commands right away, and save it among your devices. The database is built on a PC from the [Logitech Harmony IR archive](https://github.com/pickysysadmin/logitech-harmony-ir-archive) (see below): CardHarmony does not include it.
- **Flipper Zero `.ir` files**: browse the SD card, try any `.ir` file (for example from [Flipper-IRDB](https://github.com/Lucaslhm/Flipper-IRDB)) and save it among your devices. Parsed protocols: NEC, NECext, NEC42, NEC42ext, Samsung32, SIRC, SIRC15, SIRC20, RC5, RC5X, RC6; raw signals at any carrier.
- **Hold to repeat**: as on a Harmony, a key sends its press, then, for as long as it is down, the part its code sends while held (NEC repeat frames, a remote's own repeat...), one right after the other. Keys pressed while a code is still going out wait their turn.
- **Sleep**: when the screen goes off (Settings; with `never` it does not sleep) the Cardputer sleeps too, and any key but `fn`, `shift`, `ctrl`, `opt` and `alt` brings it back where it was; that key only wakes it. The SD card is put to rest as well: without that it can draw ten times more than all the rest. While it sleeps its USB port disappears from the computer.

## Install

Download `CardHarmony-<version>.bin` from the releases, then either:

- **M5 Launcher**: copy it to the SD card and install it from there;
- **esptool** (or [esptool-js](https://espressif.github.io/esptool-js/) in Chrome / Edge): write it at `0x0`.

## The SD card

Everything lives in a `CardHarmony` folder on the microSD card (FAT32):

```
CardHarmony/
  setup.json     your devices and activities (optional), see docs/setup.md
  keymap.txt     your own key layout (optional), see docs/setup.md
  ir/            one Flipper .ir file per device
  db/            the Logitech database (optional), built with tools/build_db.py
```

With only an `ir` folder, every `.ir` file in it is a device. `setup.json` adds activities, power handling, key maps and screen pages. `examples/CardHarmony` is a small example to start from.

### The Logitech database

On a PC with Python 3:

```
python3 tools/build_db.py
```

It asks whether to download the [archive](https://github.com/pickysysadmin/logitech-harmony-ir-archive) (one zip of about 215 MB, read without unpacking it) or to use a copy you have, a folder or a zip. It writes `CardHarmony/db` (about 137 MB, four files) next to the script: copy that `CardHarmony` folder to the SD card. At the end it prints the MD5 of `codesets.bin`, to check the copy on the card (`certutil -hashfile E:\CardHarmony\db\codesets.bin MD5` on Windows). `build_db.py --help` lists the ways to skip the questions. The archive's own README says its author makes no claim about the copyright status of the Logitech data: decide for yourself whether it suits you. Each command is stored exactly as the archive's Pronto code, with its repeat part.

### From Afterglow

Activities are made in Afterglow, or by hand in `setup.json`, not on the Cardputer. An [Afterglow](https://github.com/harmonic-afterglow/afterglow) project (the shareable `.afterglow` file, or its `project.json`) becomes a CardHarmony folder with:

```
python3 tools/afterglow_to_sd.py
```

It asks for the project (it finds one next to the script by itself) and writes `CardHarmony/setup.json` and `CardHarmony/ir/` next to the script; `afterglow_to_sd.py <project> <SD card>` skips the questions and writes to the card. `db/`, and devices you saved on the Cardputer, are left alone.

- Devices keep their key maps, screen pages and power commands, whether they were read from a remote or added from Afterglow's database. As on the remote, a command a key sends is not on the screen too, unless you put it on the device's page in Afterglow.
- Activities keep their keys, screen buttons, start, and the devices they turn on and off. Pauses, inputs and numbers in a sequence are converted.
- Codes go out as the Harmony sends them: how many times a press repeats its code, what a held key sends, the closing silences, and the second version of codes with a toggle bit (Philips RC5 and the like), used at every other send.
- Whatever cannot be converted (commands at an activity's end, favourite channels, inputs reached only by stepping through them, held steps) is listed at the end, with the count of codes and keys. If the project's format is newer than the one the script knows (Afterglow 0.3.0), it says so and asks before going on.

Any `.ir` file in `ir/` that `setup.json` does not use shows up as a device of its own; the script names those left by an earlier conversion.

## Keys

In an activity or a device:

| Keys | |
| --- | --- |
| `W` `E` / `A` `S` | the four screen buttons |
| `Fn` + `,` / `/` | previous / next page of screen buttons |
| `Tab` | switch between the screen buttons and the list of every command |
| `1` ... `0` | digits |
| `;` `.` `,` `/` | arrows (up, down, left, right) |
| `Enter` (ok) | OK |
| `Del` | Exit |
| `O` | Menu |
| `U` | guide |
| `I` | info |
| `=` `-` | volume + / − |
| `M` | mute |
| `]` `[` | channel + / − |
| `L` | previous channel |
| `'` | Enter (the "E" key of the Harmony) |
| `R` `G` `Y` `B` | red, green, yellow, blue |
| `Space` `P` `C` | play, pause, stop |
| `X` `V` | rewind, fast forward |
| `Z` `N` | skip back, skip forward |
| `K` | record |
| `Fn` + `O` | all off |
| `Fn` + `S` | save the device you are trying (database or file) among your devices; in a saved device, pressed twice, remove it |
| `Esc` | back; stops a running sequence |

In the command list the arrows scroll and ok sends the selected command; every other key keeps sending its own. A device without screen pages of its own (a plain `.ir` file, a database model) gets them as MyHarmony made them: the screen buttons hold the commands that no key sends, power commands first.

The keys send Logitech's button names (`VolumeUp`, `Number1`...), so `setup.json` uses those names; `keymap.txt` can move them to other keys.

In the activity list, `1` ... `9` start an activity directly. In lists, `;` `.` move, `,` `/` jump a page, ok opens, and typing filters the database and the file lists. In an activity that switches devices on or off, "Device states" at the top of the command list shows what the remote believes is on, and lets you resend a power command or correct it.

Settings: text size (normal or large), when the screen dims and turns off, whether the LED lights up while a code is sent, and whether CardHarmony starts on the home screen or, like a Harmony, inside the activity you were using. The key that wakes the screen does nothing else.

The LED of the StampS3A is powered by the screen's backlight line and only works steadily at full brightness, so the screen is at 100% while awake.

## Build

[PlatformIO](https://platformio.org/):

```
pio run
```

The merged image for `0x0` is `.pio/build/cardputer-adv/firmware.factory.bin`. The GitHub Actions build the same image.

`test/host_test.cpp` runs the core (`.ir` files, database, setup) on a PC against an SD card folder:

```
g++ -std=gnu++17 -I<ArduinoJson>/src -o host_test test/host_test.cpp src/core/*.cpp
./host_test <sd_folder> setup
```

## Credits and licences

- CardHarmony: MIT (`LICENSE`).
- `lib/M5Cardputer`: [M5Cardputer](https://github.com/m5stack/M5Cardputer) by M5Stack (MIT), copied without the IRremote dependency, which only its examples use.
- [M5GFX](https://github.com/m5stack/M5GFX), [M5Unified](https://github.com/m5stack/M5Unified) by M5Stack (MIT) and [ArduinoJson](https://github.com/bblanchon/ArduinoJson) by Benoît Blanchon (MIT), fetched at build time.
- [Afterglow](https://github.com/harmonic-afterglow/afterglow) makes the projects CardHarmony converts, and keeps the real Harmony remotes alive. How a Harmony sends its codes (press, held part, toggle bit, delays) comes from Danny Bloe's [harmony-explorations](https://github.com/dannybloe/harmony-explorations) and from Afterglow.
- The device database comes from the [Logitech Harmony IR archive](https://github.com/pickysysadmin/logitech-harmony-ir-archive) by pickysysadmin. The `.ir` format is the Flipper Zero's.

Logitech and Harmony are trademarks of Logitech International S.A., used here only to say where the idea and the data come from. M5Stack and Cardputer are trademarks of M5Stack Technology. Flipper Zero is a trademark of Flipper Devices Inc.
