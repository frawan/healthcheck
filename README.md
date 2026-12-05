# Laptop Status Screen

A live, gauge-style status screen for a Windows laptop: CPU, memory, network, storage, battery and graphics,
updated every second in your browser, plus **media controls** (play/pause, next, volume) with the title of what's playing.
It can also be shown on an **Android phone connected by USB**, so the phone works as a small side display and remote.

- Runs locally on `http://127.0.0.1:8765`. It is **never reachable from the network**.
- Needs **no admin rights**. Two small Python packages (`psutil`, and `winrt-Windows.Media.Control` for the song title).
- Anything Windows can't report is shown as **"not available"**, never a made-up value.
- Light on resources: the page header shows the tool's own CPU and memory use.

## What it shows

| Panel | Details |
|---|---|
| **Processor** | Total CPU and each thread (same "% Processor Utility" measure as Windows 11 Task Manager), live clock speed, process count, uptime |
| **Memory** | Used / total, RAM sticks (e.g. "2 of 2 slots · 2 × 8 GB DDR5-5600"), top 5 apps by memory |
| **Network** | Download / upload speed, 60-second graph, ping to your router, internet check |
| **Storage** | Every local drive (C:, D:, E: …, found automatically) used / total, disk busy % and speed. USB sticks and network drives are left out |
| **Battery** | Charge, charging state, battery health (capacity left vs. new) and charge cycles. Hidden on PCs without a battery |
| **Graphics** | GPU usage |
| **Media** | What's playing (title, artist/channel, app, playing/paused), with ⏮ ⏯ ⏭ and volume down / mute / up |

CPU temperature is not shown: reading it on Windows needs admin rights and a hardware driver.

### USB status panel (optional hardware)

An ESP32-S3 with a 3.5" screen can show the same data as a small desk panel, plugged in by USB.
Parts, wiring and setup: [panel/README.md](panel/README.md).

### Media controls

The buttons work like the media keys on a keyboard, so they control whatever Windows sees as playing:
YouTube in Chrome or Edge, Spotify, Windows Media Player, VLC and others. From the phone they work as a remote.

- If several things are playing, Windows picks one (usually the one you used last). The panel shows which app.
- **Next / Previous** work in playlists. On a single YouTube video they may do nothing.
- The panel controls what is already playing. It can't open or search for music.
- Volume buttons change the laptop's main volume and show Windows' volume pop-up.

## Requirements

- Windows 10 or 11
- Python 3.10 or newer from [python.org](https://www.python.org/downloads/windows/)
  (during setup, tick **"Add python.exe to PATH"**)

## Quick start

1. Download this repository (green **Code** button → **Download ZIP**) and unzip it, e.g. to `D:\Tools\LaptopStatus`.
2. Double-click **`run.bat`**.
   The first run creates a private Python environment (`.venv`) and installs the packages. This needs internet once and takes about a minute.
   When an update adds a package, `run.bat` installs it on the next start.
3. Your browser opens **http://127.0.0.1:8765**. Close the black window to stop the app.

<details>
<summary>Manual start (PowerShell or Command Prompt)</summary>

```cmd
cd /d D:\Tools\LaptopStatus
python -m venv .venv
.venv\Scripts\python -m pip install -r requirements.txt
.venv\Scripts\python app.py
```
Add `--no-browser` to start without opening the browser.
</details>

## Show it on an Android phone (USB)

The phone opens the same page over the USB cable. Android's `adb reverse` makes the phone's own
`127.0.0.1:8765` lead to the laptop, so **nothing goes over Wi-Fi or the network**.

### One-time setup on the laptop

1. Download **SDK Platform-Tools for Windows** from Google:
   <https://developer.android.com/tools/releases/platform-tools>
   (a zip file; no installation and no admin needed).
2. Unzip it **into the app folder**, so this file exists:
   `LaptopStatus\platform-tools\adb.exe`

### One-time setup on the phone

**1. Turn on Developer options.** Tap the build number **7 times** until you see "You are now a developer".
Where to find it:

| Phone | Where to tap 7 times |
|---|---|
| Samsung | Settings → About phone → Software information → **Build number** |
| Xiaomi / Redmi / POCO | Settings → About phone → **OS version** (or **MIUI version**) |
| Google Pixel | Settings → About phone → **Build number** |
| Oppo / Realme / OnePlus | Settings → About device → Version → **Build number** |
| Vivo | Settings → System management → About phone → Software version → **Version** |
| Most others | Settings → About phone → **Build number** (use the search box: "build number") |

Enter your phone PIN if asked.

**2. Turn on USB debugging.** Open **Developer options** and switch on **USB debugging**.

| Phone | Where Developer options is |
|---|---|
| Samsung | Settings → **Developer options** (bottom of the list) |
| Xiaomi / Redmi / POCO | Settings → Additional settings → **Developer options** |
| Google Pixel | Settings → System → **Developer options** |
| Others | Settings → System → Developer options (or search "developer") |

Xiaomi phones also have **"USB debugging (Security settings)"**. It is not needed for this app.

**3. Allow this laptop.**
1. Start `run.bat` on the laptop.
2. Plug the phone in with a USB **data** cable (some cheap cables only charge).
3. On the phone, tap **Allow** on *"Allow USB debugging?"* and tick **"Always allow from this computer"**.
   If no prompt appears, pull down the notification shade, tap the USB notification and choose
   **File transfer**, then unplug and plug in again.

### Every day

1. Start `run.bat` on the laptop and plug in the phone.
2. Wait until the laptop page header says **"phone: connected (USB)"** (checked every 5 seconds).
3. On the phone, open **Chrome** and go to **http://127.0.0.1:8765**.

On the phone:
- **Portrait:** one-column phone layout; scroll down for all panels.
- **Landscape:** the full dashboard.
- **Tap anywhere** to go full screen (hides the browser bar). Tap again or press Back to leave.
- The screen stays on while the page is open. The phone charges from the laptop meanwhile.

### Phone troubleshooting

| You see | What to do |
|---|---|
| Header says nothing about the phone | `platform-tools\adb.exe` is missing or in the wrong folder. Restart `run.bat` after fixing it |
| "phone: tap Allow on the phone" | Unlock the phone and tap **Allow** on the USB debugging prompt |
| Phone browser: "site can't be reached" | Wait 5 seconds after plugging in, then reload. Check the laptop header says "connected" |
| Media panel: "song title: not available" | Close the black window and start `run.bat` again, with internet, so it can install the title package. The buttons work without it |
| No prompt on the phone | Use a data cable, set USB mode to **File transfer**, re-plug. In Developer options, tap **Revoke USB debugging authorizations** and try again |

### Security notes

- **USB debugging lets a trusted computer control the phone.** Only tap Allow on your own computer,
  and turn USB debugging off when you stop using this.
- While linked, other apps on the phone could also open `127.0.0.1:8765` and see the laptop's status.
- `adb` leaves a small helper (`adb.exe`) running on the laptop until you sign out or restart.
- While linked, the phone can also use the media buttons (that is the point), and so could another app on the phone.

## How the numbers are measured

- **CPU** uses Windows' "% Processor Utility" counter, the one Task Manager uses on Windows 10/11.
  It accounts for clock speed, so it can read higher than the older "% Processor Time".
- **Memory per app** is the working set, so it can read slightly higher than Task Manager's Processes tab.
  Chrome and similar apps are grouped into one line with their process count.
- **RAM sticks** come from the laptop's hardware table (SMBIOS). Soldered memory also shows as a slot.
- **Battery health** = full-charge capacity ÷ design capacity, from the battery driver.
  Some batteries don't report cycle counts.
- **Internet** pings 1.1.1.1 / 8.8.8.8. If a firewall blocks ping, it tries a direct connection to
  1.1.1.1:443 and shows "(TCP)". "no reply" can also mean internet only works through a proxy.
- **Ping to gateway** uses Windows' built-in ICMP function, with no admin and no console window.

## Privacy

- The web server listens on **127.0.0.1 only** and rejects requests that don't use that address
  (protection against DNS-rebinding tricks from websites).
- The media buttons accept only six fixed actions (previous, play/pause, next, volume down, mute, volume up).
  A request must come from the status page itself: other websites open in your browser are refused
  (Origin check plus a custom header that cross-site pages can't send).
- The song title is read from Windows' media controls only while the page is open, and is never stored.
- Nothing is sent anywhere. The only outside traffic is the internet check (ping / connection to 1.1.1.1 and 8.8.8.8).

## Files

| File | Purpose |
|---|---|
| `app.py` | The local server and all readings |
| `index.html` | The status page |
| `run.bat` | Double-click start; sets up `.venv` on first run |
| `requirements.txt` | Python package list (`psutil`, `winrt-Windows.Media.Control`) |

## Uninstall

Delete the folder. Nothing is installed elsewhere. If you set up the phone, also turn off USB debugging on it.
