# USB status panel (ESP32-S3 + 3.5" screen)

A small hardware panel that shows the System Status data. Work in progress, built step by step.

## Parts

| Part | Notes |
|---|---|
| ESP32-S3-DevKitC-1 or YD-ESP32-S3 (N8R2 or N16R8) | Two USB-C ports: use the one labelled **USB** |
| 3.5" TFT, ILI9488, SPI, 320×480 | Tested model: KMRTM35018-SPI (14-pin header) |
| Female-to-female jumper wires | 8 for the screen |
| USB-A to USB-C data cable | Must carry data, not only charge |

## Wiring

| Screen pin | ESP32-S3 pin |
|---|---|
| VCC | 3V3 |
| GND | GND |
| CS | GPIO 10 |
| RESET | GPIO 8 |
| D/C | GPIO 9 |
| SDI (MOSI) | GPIO 14 |
| SCK | GPIO 13 |
| LED | 3V3 |
| SDO (MISO) | not connected |
| T_CLK, T_CS, T_DIN, T_OUT, T_IRQ | not connected |

Unplug the USB cable while wiring. Both power wires go to the two **3V3** pins; no 5V wire is used
(on some boards, such as the YD-ESP32-S3, the 5V pin gives no power unless a solder pad is bridged).

## Arduino IDE setup (once)

1. Install **Arduino IDE 2** from arduino.cc (choose "Only for me" in the installer).
2. **File → Preferences → Additional boards manager URLs**, add:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. **Tools → Board → Boards Manager**, search **esp32**, install **esp32 by Espressif Systems** (tested with 3.3.x; 4.0.0 also compiled).
4. **Tools → Manage Libraries**, search **LovyanGFX**, install **LovyanGFX by lovyan03**.

## Step 1: hello test

1. Open `panel/hello_panel/hello_panel.ino`.
2. Plug the board in (port labelled **USB**).
3. Tools settings:
   - Board: **ESP32S3 Dev Module**
   - Port: the new COM port that appears
   - USB CDC On Boot: **Enabled**
   - Flash Size: **8MB**
   - PSRAM: **Disabled** (not needed yet)
4. Click **Upload** (→). If it fails with "no serial data received": hold **BOOT**, tap **RST**, release **BOOT**, and upload again.

Expected: colour bars RED, GREEN, BLUE, WHITE at the top, "Hello!", and a counter that goes up every second.

| You see | Fix |
|---|---|
| White screen only | Check CS, D/C, RESET, SCK, SDI wires |
| Black screen, nothing | Check LED → 3V3 and VCC → 3V3 |
| Colours shifted (red shows green, white shows cyan) | A colour such as `TFT_RED` was stored in a `uint32_t`. Use `uint16_t` (LovyanGFX reads `uint32_t` as RGB888) |
| Blank white screen with the backlight on | Check the 5 signal wires; keep `USE_ST7796 0` for this screen |
| Red and blue swapped | Set `cfg.rgb_order = true` |
| Colours look like a negative | Set `cfg.invert = true` |
| Picture upside down | Change `tft.setRotation(1)` to `3` |

## Step 2: live data from the laptop

1. Open `panel/status_panel/status_panel.ino` and **Upload** (same Tools settings as step 1).
   The panel shows "Waiting for the laptop...".
2. **Close the Serial Monitor** in Arduino IDE (only one program can use the COM port).
3. Start `run.bat`. It installs `pyserial` once, then finds the panel by its USB ID and sends
   one line per second. Within a few seconds the panel shows CPU, RAM, network, internet,
   disk C:, battery (or GPU on desktops) and what is playing.

Notes:
- To upload new panel code, **close run.bat first**: while it runs, it holds the COM port.
- Titles in non-Latin scripts (Urdu, Arabic...) can't be shown with the panel's fonts; the panel
  says "(title not in Latin letters)".
- CPU temperature is not shown (needs admin rights on Windows).

## Step 3: namaz times

The panel also shows today's prayer times (start times, Karachi method, Hanafi Asr), sunrise,
sunset and a countdown to the next prayer.

- run.bat running: system stats and namaz times alternate every 10 seconds.
- run.bat closed: namaz times only.
- City: set `CITY`, `LAT`, `LNG` at the top of `status_panel.ino` (default Lahore).

The board has no clock battery, so it needs the time from somewhere:
- **Laptop:** run.bat sends the time every second.
- **Wi-Fi (optional):** copy `secrets.example.h` to `secrets.h`, put in your network
  (a phone hotspot works; it must be **2.4 GHz**) and upload again. Wi-Fi is used only to fetch
  the time and is then switched off; it checks again every 12 hours. `secrets.h` is ignored by git.
- Neither: the panel shows "Waiting for the time" instead of guessing.

After a power cut it needs the laptop or Wi-Fi again. A DS3231 clock module would remove that need.

## Step 4: pictures, Ayah and Hadith cards, GIFs (from folders on the laptop)

run.bat copies these to the board **over the USB cable**. Nothing goes online and there's no Arduino
upload: put files in a folder and within about 10 seconds they're on the panel. Delete a file and it's
deleted from the board too. The board keeps them, so they also show on plain USB power without the laptop.

| Folder (inside the healthcheck folder) | What to put there |
|---|---|
| `panel\content\photos` | Your pictures (JPG, PNG, WEBP, BMP). Cropped to fill the screen; end a name in `-fit` to show the whole picture (slides, text, wide photos). Shown in name order: `1-....jpg`, `2-....jpg` |
| `panel\content\ayah` | Ayah cards, 480 × 320 JPG. **Only cards that have been approved.** One per day, by date |
| `panel\content\hadith` | Hadith cards, the same way |
| `panel\content\gifs` | GIFs. Made smaller automatically if bigger than the screen |

- run.bat makes the folders the first time it runs, and installs **Pillow** (it needs internet once; no admin rights).
- The run.bat window shows what happened, e.g. `Panel files: up to date (3 pictures, 30 ayah, 30 hadith, 2 GIFs; 2100 KB of about 4400 KB)`.
- The board has about 4.4 MB for all of this. If it's full, Ayah and Hadith cards are kept first, then GIFs, then pictures, and run.bat says what didn't fit.
- `panel/content/` is ignored by git, so your pictures never go to GitHub.

**One-time setup** (from version 2.10): `status_panel` has a `partitions.csv` file, which gives the storage the
rest of the 8 MB flash. Keep **Tools → Partition Scheme → Huge APP (3MB No OTA/1MB SPIFFS)** selected (the app
size must match) and upload `status_panel` once. The first start formats the storage, so the old GIFs are gone
from the board until run.bat sends them again. In the Serial Monitor the board prints
`panel: storage has ... (... of 4800 KB used)`. If it says about 880 KB instead, Arduino IDE ignored
`partitions.csv`: everything still works, with less room.

`photos.h`, `deen.h`, `status_panel/data`, `make_photos.py` and `fit_gifs.py` are no longer used; old copies of them can be deleted.

## Step 5: touch pads (TTP223)

Each pad is powered from its own ESP32 pin, so no breadboard is needed and the screen wires
are not touched.

| Pad | IO | VCC | GND | Tap | Hold (1 s) |
|---|---|---|---|---|---|
| 1 Screen | 4 | 15 | GND next to 5Vin | next screen | hold this screen / rotate again |
| 2 Media | 5 | 16 | GND at USB end, other row | play/pause on the laptop | next track |
| 3 Volume | 6 | 17 | the other GND at USB end | volume up | volume down (keeps going while held) |

- A pad that isn't wired yet is simply ignored, so you can add them one at a time.
- Pad 2 needs run.bat running (v2.7.0 or later): the panel sends the command over USB and the
  app presses the media key, the same as the buttons on the page.
- Pads 2 and 3 need run.bat running (v2.7.0 or later).

## Step 6: alerts, big clock, weather, Ramzan / Eid countdown

The screens now rotate: **[alert] → [stats] → namaz → clock → [weather] → [pictures]**, every
10 seconds. Screens in brackets appear only when they have something to show.

- **Alerts** (laptop connected): CPU or RAM at 90% or more for 30 s, disk C: at 95% or more,
  battery at 20% or less while on battery, or no internet for 20 s. A new alert jumps straight to
  the red alert screen. Limits are at the top of `status_panel.ino`.
- **Big clock**: time, date, Hijri date and the next prayer. `CLOCK_24H` switches 12/24 hour.
- **Weather** from Open-Meteo (free, no account or key). With run.bat the laptop fetches it every
  15 minutes; without the laptop the board fetches it over the hotspot every 30 minutes (the
  hotspot must be on). The screen is skipped if the weather is more than 3 hours old.
- **Hijri date and countdown** at the bottom of the namaz screen: "Ramzan in ~N days", during
  Ramzan "Ramzan day N, Eid in ~N days", then Eid ul-Adha. Dates come from the Umm al-Qura
  calendar (1446-1460 AH). `HIJRI_ADJ = -1` puts it one day after Saudi, as is usual in Pakistan;
  set 0 if your calendar matches Saudi. The real start always depends on moon sighting, hence "~".

## Step 7: the RGB light on the board

The square LED marked **RGB** (GPIO 48) shows what's going on, brightest first:

| When | Light |
|---|---|
| An alert is on | three quick red flashes, repeating |
| Namaz time (first 5 minutes) | soft white glow, gently pulsing |
| 10 minutes before a namaz | slow green breathe |
| A touch pad is pressed | quick blue blink |
| Music playing on the laptop | slow cyan breathe |
| Otherwise | off |

Brightness and timings are at the top of `status_panel.ino` (`LED_MAX`, `LED_PRE_MIN`,
`LED_GLOW_MIN`). If the LED stays dark, close the small **RGB** solder bridge on the back of the
board (some YD boards ship with it open).

### Colour modes (for Maniha, Abiha and Umar)

Hold **any two pads together** for a second to switch the RGB light's colour mode. The name
shows briefly on the screen, and the choice is remembered after power off:

Normal lights → **Maniha mode** (pink breathe) → **Abiha mode** (purple breathe) → **Umar mode** (blue breathe) → Rainbow →
Candy (pink-purple-blue) → Sparkle → back to normal.

Alerts and namaz lights still come first; the colour mode shows the rest of the time.

## Step 8: Ayah of the day and Hadith for kids

Two more screens in the rotation: one Ayah card and one Hadith card per day, chosen by date (the list
repeats when it runs out). The cards are pictures made on a computer, because the board can't draw Arabic
or Urdu text (see `panel/tools/deen`). **Every card is approved before it goes on the board.** Approved
cards go in `panel\content\ayah` and `panel\content\hadith` (Step 4). Empty folders = the two screens are skipped.

## Step 9: Dollar rate

A screen with the US dollar mid-market rate in rupees, the POC rate (rate x 0.97) under it, and the
date and time of the rate. The rate comes from ExchangeRate-API (free key, updated once a day).

1. Make a free key at exchangerate-api.com.
2. Add it to `status_panel/secrets.h` (ignored by git):
   `#define RATE_API_KEY "your-key"`
3. Upload `status_panel`. run.bat reads the key from the same `secrets.h`, so it's kept in one place.

With run.bat running the laptop fetches the rate; without it the board fetches it over the hotspot.
The last rate is kept on the board, and it's marked OLD in red after 2 days.

## Step 10: GIFs

1. Install the **AnimatedGIF** library (Library Manager, by Larry Bank). The sketch needs it to compile.
2. Put your GIFs in `panel\content\gifs` (Step 4). Smaller GIFs (e.g. 240 × 160) play smoother.
