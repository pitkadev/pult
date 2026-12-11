<p align="center">
  <img src="docs/banner.png" alt="Pult: universal IR remote for M5Stack Cardputer" width="100%">
</p>

<p align="center">
  <a href="https://github.com/pitkadev/pult/releases/latest"><img src="https://img.shields.io/github/v/release/pitkadev/pult?style=flat-square&color=5aa9ff" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/device-Cardputer%20%7C%20Cardputer%20ADV-ff9a3d?style=flat-square" alt="Cardputer and Cardputer ADV">
  <img src="https://img.shields.io/badge/remotes-8%2C285-3ddc97?style=flat-square" alt="8,285 remotes">
  <a href="LICENSE"><img src="https://img.shields.io/github/license/pitkadev/pult?style=flat-square&color=b197fc" alt="MIT license"></a>
</p>

<p align="center">
  <b>Turn your Cardputer into a remote for your TV, projector, air conditioner and more,<br>
  without knowing anything about IR codes.</b>
</p>

---

## ✨ How it works

<img src="docs/demo.gif" alt="Pult demo" align="right" width="360">

1. Pick the **type of device**: TV, projector, air conditioner…
2. Pick the **brand**, or choose *Unknown brand*.
3. **Point** the Cardputer at the device. Pult sends power codes, one per second.
4. When the device turns on or off, press **Enter**.
5. Your **remote** opens and is saved on the home screen.

With a known brand the search takes well under a minute, and you only do it once per device.

<br clear="right">

## 🎛️ Features

|  |  |
|---|---|
| 📚 **Huge database** | 8,285 remotes from 1,613 brands, from [Flipper-IRDB](https://github.com/Lucaslhm/Flipper-IRDB) |
| 🔍 **Finds the code for you** | Tries the most common power codes first, even if you don't know the brand |
| 🎮 **Real remotes** | Named buttons with icons: Power, Volume, Input, Keystone, Temp +… Hold Enter to repeat, and use the number keys for digits |
| ⭐ **Saved remotes** | Every remote you find stays on the home screen, one key away |
| 📡 **Many protocols** | NEC, NECext, NEC42, Samsung32, RC5, RC5X, RC6, SIRC 12/15/20, Kaseikyo, RCA and raw signals |
| 🖥️ **Both Cardputers** | Cardputer ADV and the original Cardputer (v1.0 / v1.1) |
| 🎨 **Polished UI** | Smooth animations, 5 colour themes, brightness control, auto-dim to save battery |

<p align="center"><img src="docs/screens.png" alt="Pult screens" width="100%"></p>

## 🚀 Quick start

You need an **M5Stack Cardputer** (any model) and a **microSD card** (FAT32, at least 64 MB free).

### Step 1: put the remote database on the SD card

1. Download **[pult-db.zip](https://github.com/pitkadev/pult/releases/latest/download/pult-db.zip)** (4 MB).
2. Unzip it to the **root** of the SD card. The card should then look like this:
   ```
   SD card
   └── pult/
       ├── cats.tsv
       ├── remotes.dat
       └── …
   ```
3. Put the card into the Cardputer.

### Step 2: install the firmware

Choose whichever way suits you:

<details open>
<summary><b>M5Burner</b> (easiest)</summary>

1. Open [M5Burner](https://docs.m5stack.com/en/download) and go to the **Cardputer** section.
2. Search for **Pult** and click **Download**, then **Burn**.

   *The M5Burner listing is waiting for M5Stack's review. Until then, use one of the other two ways.*

</details>

<details>
<summary><b>A launcher</b> (M5Launcher, Bruce launcher…)</summary>

1. Download `Pult-x.y.z.bin` from the [latest release](https://github.com/pitkadev/pult/releases/latest).
2. Copy it to the SD card and start it from your launcher.

</details>

<details>
<summary><b>esptool</b> (command line)</summary>

Download `Pult-x.y.z-full.bin` from the [latest release](https://github.com/pitkadev/pult/releases/latest) and run:

```sh
esptool.py --chip esp32s3 write_flash 0x0 Pult-x.y.z-full.bin
```

If the Cardputer doesn't show up on USB, hold the **G0** button while you plug the cable in.

</details>

## 📖 Guide

### Finding a remote

1. On the home screen, choose **Find a new remote**.
2. Choose the device type. If yours isn't listed, choose **All devices**.
3. Choose the brand. Just start typing to search, e.g. `eps` finds *Epson*.
   Don't know the brand? Choose **Unknown brand** at the top.
4. Point the Cardputer's IR LED at the device from 1–3 m away. Pult sends about one code per second.
   **As soon as the device reacts, press Enter.**
5. Pult sends that code once more. Did the device react again?
   - **Yes:** done. The remote opens and is saved.
   - **No:** Pult tries the code before it, in case you pressed Enter a moment late.
     After three "No" answers the search goes on.

> 💡 **Tip:** search while the device is **off**. One press turns it on, but many projectors need two presses to turn off.

> 💡 **Tip:** while searching, **Space** pauses. Then **← →** step through the codes by hand, and **↑ ↓** change the speed.

### Using a remote

- Move with the arrow keys, then press **Enter** to send a button.
- **Hold Enter** to repeat the button (volume, channels, temperature).
- The **number keys 0–9** press the digit buttons directly.
- **Tab** opens the remote's menu:
  - **Try another variant**: many models share one power code but have different other buttons.
    If some buttons don't do what they say, try the next variant.
  - **All models of this brand**: choose your exact model from a list.
  - **Save / remove** the remote on the home screen.

### Keys

| Key | What it does |
|---|---|
| `;` `.` `,` `/` | arrows: up, down, left, right |
| `Enter` | choose / press a button |
| `` ` `` (Esc) or `Del` | back |
| `Tab` | menu (on the home screen: brightness, colour, about, exit) |
| `Space` | pause / resume the search |
| `R` | restart the search, or send the code again while checking it |
| `0`–`9` | digit buttons on a remote |

### Settings

Press **Tab** on the home screen to change the **brightness** and the **colour theme**, see the
version, or **exit to your launcher**. The screen dims after a minute without key presses. Press
any key to wake it.

## 🛠️ Troubleshooting

| Problem | Fix |
|---|---|
| **"No remote database"** | The `pult` folder is missing, or isn't in the root of the card. See [step 1](#step-1-put-the-remote-database-on-the-sd-card). |
| **"No SD card"** | Insert a FAT32 card and press Enter. |
| **The device never reacts** | Check the IR LED: a phone camera shows it flashing purple while Pult sends. (Some iPhone main cameras filter IR; try the front one.) Get closer and point straight at the device. |
| **Some buttons do the wrong thing** | Tab → **Try another variant**, or Tab → **All models of this brand**. |
| **"Exit to launcher" restarts Pult** | That is normal when Pult was flashed on its own, without a launcher. |

Updating the database is safe: unzip the new `pult-db.zip` over the old folder. Your saved
remotes are stored in `/pult/my.tsv`, which the zip doesn't include, so they stay.

## 🧑‍💻 For developers

<details>
<summary><b>Building the firmware</b></summary>

You need [PlatformIO](https://platformio.org/).

```sh
cd firmware
pio run                 # build
pio run -t upload       # build and flash over USB
```

`tools/release.sh` builds a whole release into `dist/`: the app, the full flash image and
`pult-db.zip`. It clones Flipper-IRDB if you don't give it a checkout.

</details>

<details>
<summary><b>Building the database</b></summary>

```sh
git clone --depth 1 https://github.com/Lucaslhm/Flipper-IRDB.git ir/Flipper-IRDB
python3 tools/mkdb.py ir out/pult
```

`mkdb.py` sorts remotes into device types and merges duplicates. It gives buttons readable names
and a sensible order, and ranks power codes by how many brands use them. The file formats are
described at the top of the script. To add your own `.ir` files, put them under
`ir/Other-IRDB/<brand>/`.

</details>

<details>
<summary><b>Project layout</b></summary>

| Path | What |
|---|---|
| `firmware/src/main.cpp` | keys, code search, IR output (RMT on GPIO 44), SD card, settings, USB console |
| `firmware/src/ui.cpp` | all screens |
| `firmware/src/ir.cpp` | protocol + address + command → IR timings |
| `firmware/src/db.cpp` | reads the database |
| `firmware/src/kit.cpp` | small UI kit: lists, menus, dialogs, toasts |
| `firmware/src/board.h` | display and keyboard of both Cardputer models |
| `sim/` | renders every screen on a PC (`make DB=../dist/sdcard && ./view.py`), plus `irtest`, which encodes every signal in the database |
| `tools/pultdev.py` | drives a running Pult over USB: `info`, `key …`, `shot out.png`, `send <signal>`, `irtest` |
| `tools/mkfonts.py`, `tools/mkicons.py` | generate the bitmap fonts and icons |

</details>

## 📋 Status

Pult is tested on the **Cardputer ADV**: every screen, the whole find–check–save flow, and the IR
output (carrier measured at 36/38/40/56 kHz, NEC frame timing checked). Support for the
**original Cardputer** follows M5Stack's own keyboard driver but hasn't been tested on that
hardware yet. If something doesn't work, please
[open an issue](https://github.com/pitkadev/pult/issues).

## 📄 License

[MIT](LICENSE) © Pitkadev OÜ. Third-party parts are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
The remote database comes from [Flipper-IRDB](https://github.com/Lucaslhm/Flipper-IRDB) (CC0 1.0).

<p align="center">
  <sub>Made with ☕ in Tallinn by <a href="https://pitkadev.ee">PitkaDev</a></sub><br>
  <sub><i>Pult</i> is what people call a TV remote in many Eastern European languages.</sub>
</p>
