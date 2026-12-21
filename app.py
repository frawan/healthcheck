"""
System Status - v2.6.0
Serves a live status page on http://127.0.0.1:8765 (this computer only).

Run:  python app.py            (opens the page in your browser)
      python app.py --no-browser

Anything that cannot be read is sent as null and the page shows "not available".
No admin rights needed.
"""
import ctypes
import json
import os
import queue
import re
import shutil
import subprocess
import socket
import struct
import sys
import threading
import time
import webbrowser
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import psutil

VERSION = "2.10.0"
HOST, PORT = "127.0.0.1", 8765
ALLOWED_HOSTS = {f"127.0.0.1:{PORT}", f"localhost:{PORT}"}
ALLOWED_ORIGINS = {f"http://{h}" for h in ALLOWED_HOSTS}
IS_WIN = sys.platform == "win32"
BASE_DIR = getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__)))
CONFIG_DIR = os.path.dirname(sys.executable) if getattr(sys, "frozen", False) else os.path.dirname(os.path.abspath(__file__))


ACTIVE_WINDOW = 15      # seconds: heavier reads run only while the page is open
PROC_EVERY = 5          # seconds between "top apps by memory" scans
DISK_EVERY = 30         # seconds between C:/D: size checks
PING_EVERY = 2          # seconds between gateway pings
INET_EVERY = 5          # seconds between internet checks
ADB_EVERY = 5           # seconds between checks for a USB-connected Android phone
BATTERY_HEALTH_EVERY = 600  # battery wear changes slowly: every 10 minutes
MEDIA_EVERY = 2         # seconds between "now playing" reads while the page is open
INET_TARGETS = ("1.1.1.1", "8.8.8.8")   # Cloudflare and Google public DNS

FRIENDLY = {
    "chrome.exe": "Chrome", "msedge.exe": "Edge", "firefox.exe": "Firefox",
    "ms-teams.exe": "Microsoft Teams", "teams.exe": "Microsoft Teams",
    "outlook.exe": "Outlook", "olk.exe": "Outlook (new)", "winword.exe": "Word",
    "excel.exe": "Excel", "powerpnt.exe": "PowerPoint", "onedrive.exe": "OneDrive",
    "sqldeveloper64w.exe": "Oracle SQL Developer", "sqldeveloper.exe": "Oracle SQL Developer",
    "claude.exe": "Claude", "code.exe": "VS Code", "explorer.exe": "File Explorer",
    "msedgewebview2.exe": "Edge WebView2", "memory compression": "Memory Compression",
    "memcompression": "Memory Compression", "svchost.exe": "Windows services (svchost)",
    "searchhost.exe": "Windows Search", "msmpeng.exe": "Microsoft Defender",
    "dwm.exe": "Desktop Window Manager",
    "vmmem": "WSL / Virtual machine", "vmmemwsl": "WSL", "python.exe": "Python",
    "pythonw.exe": "Python", "java.exe": "Java", "javaw.exe": "Java",
}


# ---------------------------------------------------------------- Windows helpers
class Pdh:
    """Windows performance counters through pdh.dll (no extra installs).
    Used for live CPU clock, GPU usage and disk busy time."""
    FMT_DOUBLE, FMT_NOCAP100 = 0x200, 0x8000
    MORE_DATA = 0x800007D2

    def __init__(self):
        self.ok, self.c = False, {}
        if not IS_WIN:
            return
        try:
            d = self.d = ctypes.WinDLL("pdh.dll")
            vp, ul = ctypes.c_void_p, ctypes.c_ulong
            d.PdhOpenQueryW.argtypes = [ctypes.c_wchar_p, ctypes.c_size_t, ctypes.POINTER(vp)]
            d.PdhAddEnglishCounterW.argtypes = [vp, ctypes.c_wchar_p, ctypes.c_size_t, ctypes.POINTER(vp)]
            d.PdhCollectQueryData.argtypes = [vp]
            d.PdhGetFormattedCounterValue.argtypes = [vp, ul, ctypes.POINTER(ul), ctypes.POINTER(_FMT)]
            d.PdhGetFormattedCounterArrayW.argtypes = [vp, ul, ctypes.POINTER(ul), ctypes.POINTER(ul), vp]
            for f in (d.PdhOpenQueryW, d.PdhAddEnglishCounterW, d.PdhCollectQueryData,
                      d.PdhGetFormattedCounterValue, d.PdhGetFormattedCounterArrayW):
                f.restype = ctypes.c_long
            self.q = vp()
            self.ok = d.PdhOpenQueryW(None, 0, ctypes.byref(self.q)) == 0
        except Exception:
            self.ok = False

    def add(self, key, path):
        if not self.ok:
            return
        h = ctypes.c_void_p()
        try:
            if self.d.PdhAddEnglishCounterW(self.q, path, 0, ctypes.byref(h)) == 0:
                self.c[key] = h
        except Exception:
            pass

    def collect(self):
        if self.ok and self.c:
            try:
                self.d.PdhCollectQueryData(self.q)
            except Exception:
                pass

    def value(self, key, nocap=False):
        h = self.c.get(key)
        if h is None:
            return None
        v = _FMT()
        fmt = self.FMT_DOUBLE | (self.FMT_NOCAP100 if nocap else 0)
        try:
            if self.d.PdhGetFormattedCounterValue(h, fmt, None, ctypes.byref(v)) != 0:
                return None
        except Exception:
            return None
        return v.u.doubleValue if v.CStatus in (0, 1) else None

    def items(self, key):
        """Wildcard counter -> list of (instance name, value)."""
        h = self.c.get(key)
        if h is None:
            return None
        try:
            for _ in range(3):  # instances can change between calls
                size, count = ctypes.c_ulong(0), ctypes.c_ulong(0)
                r = self.d.PdhGetFormattedCounterArrayW(h, self.FMT_DOUBLE, ctypes.byref(size), ctypes.byref(count), None)
                if (r & 0xFFFFFFFF) != self.MORE_DATA:
                    return [] if r == 0 else None
                buf = (ctypes.c_byte * size.value)()
                r = self.d.PdhGetFormattedCounterArrayW(h, self.FMT_DOUBLE, ctypes.byref(size), ctypes.byref(count), buf)
                if r == 0:
                    arr = ctypes.cast(buf, ctypes.POINTER(_ITEM))
                    return [(arr[i].szName or "", arr[i].FmtValue.u.doubleValue)
                            for i in range(count.value) if arr[i].FmtValue.CStatus in (0, 1)]
                if (r & 0xFFFFFFFF) != self.MORE_DATA:
                    return None
        except Exception:
            return None
        return None


class _U(ctypes.Union):
    _fields_ = [("longValue", ctypes.c_long), ("doubleValue", ctypes.c_double),
                ("largeValue", ctypes.c_longlong), ("ptr", ctypes.c_void_p)]


class _FMT(ctypes.Structure):
    _fields_ = [("CStatus", ctypes.c_ulong), ("u", _U)]


class _ITEM(ctypes.Structure):
    _fields_ = [("szName", ctypes.c_wchar_p), ("FmtValue", _FMT)]


class _SPS(ctypes.Structure):
    _fields_ = [("ACLineStatus", ctypes.c_ubyte), ("BatteryFlag", ctypes.c_ubyte),
                ("BatteryLifePercent", ctypes.c_ubyte), ("SystemStatusFlag", ctypes.c_ubyte),
                ("BatteryLifeTime", ctypes.c_ulong), ("BatteryFullLifeTime", ctypes.c_ulong)]


class _ROUTE(ctypes.Structure):
    _fields_ = [(n, ctypes.c_ulong) for n in (
        "dest", "mask", "policy", "nexthop", "ifindex", "type", "proto",
        "age", "nexthopas", "m1", "m2", "m3", "m4", "m5")]


def _ipv4_to_dword(ip):
    return struct.unpack("<I", socket.inet_aton(ip))[0]


def read_battery():
    """Returns dict or None. Uses Windows' own charging flag so the state is real."""
    if IS_WIN:
        try:
            s = _SPS()
            if not ctypes.windll.kernel32.GetSystemPowerStatus(ctypes.byref(s)):
                return None
            if s.BatteryFlag == 255 or s.BatteryLifePercent == 255:
                return None
            if s.BatteryFlag & 128:
                return {"present": False}
            plugged = s.ACLineStatus == 1
            pct = int(s.BatteryLifePercent)
            if plugged:
                state = "Plugged in · charging" if s.BatteryFlag & 8 else (
                    "Plugged in · full" if pct >= 100 else "Plugged in · not charging")
            else:
                left = s.BatteryLifeTime
                state = "On battery" if left == 0xFFFFFFFF else \
                    f"On battery · {left // 3600}h {left % 3600 // 60:02d}m left"
            return {"present": True, "pct": pct, "state": state}
        except Exception:
            return None
    try:
        b = psutil.sensors_battery()
    except Exception:
        b = None
    if b is None:
        return None
    return {"present": True, "pct": round(b.percent),
            "state": "Plugged in" if b.power_plugged else "On battery"}


def default_gateway():
    if IS_WIN:
        try:
            row = _ROUTE()
            r = ctypes.windll.iphlpapi.GetBestRoute(_ipv4_to_dword("8.8.8.8"), 0, ctypes.byref(row))
            if r == 0 and row.nexthop:
                return socket.inet_ntoa(struct.pack("<I", row.nexthop))
        except Exception:
            pass
        return None
    try:  # Linux, for testing
        with open("/proc/net/route") as f:
            for line in f.readlines()[1:]:
                p = line.split()
                if p[1] == "00000000" and int(p[3], 16) & 2:
                    return socket.inet_ntoa(struct.pack("<I", int(p[2], 16)))
    except Exception:
        pass
    return None


class Pinger:
    """ICMP echo via Windows IcmpSendEcho (no admin, no console window)."""

    def __init__(self):
        self.h = None
        if not IS_WIN:
            return
        try:
            d = self.d = ctypes.WinDLL("iphlpapi.dll")
            d.IcmpCreateFile.restype = ctypes.c_void_p
            d.IcmpSendEcho.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_char_p, ctypes.c_ushort,
                                       ctypes.c_void_p, ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong]
            d.IcmpSendEcho.restype = ctypes.c_ulong
            h = d.IcmpCreateFile()
            if h and h != ctypes.c_void_p(-1).value:
                self.h = h
        except Exception:
            self.h = None

    def ping(self, ip, timeout_ms=1000):
        """Returns (ms or None, note)."""
        if self.h is None:
            return None, "not available"
        try:
            data = b"laptop-status"
            buf = ctypes.create_string_buffer(256)
            n = self.d.IcmpSendEcho(self.h, _ipv4_to_dword(ip), data, len(data), None, buf, 256, timeout_ms)
            if n:
                _addr, status, rtt = struct.unpack_from("<III", buf.raw)
                if status == 0:
                    return rtt, "ok"
            return None, "no reply"
        except Exception:
            return None, "not available"


def primary_interface():
    """Interface used for the default route: (name, ip) or (None, None)."""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))  # UDP connect sends nothing; it only picks a route
        ip = s.getsockname()[0]
        s.close()
    except OSError:
        return None, None
    try:
        for name, addrs in psutil.net_if_addrs().items():
            for a in addrs:
                if a.family == socket.AF_INET and a.address == ip:
                    return name, ip
    except Exception:
        pass
    return None, ip


def os_label():
    if IS_WIN:
        try:
            b = sys.getwindowsversion().build
            return "Windows 11" if b >= 22000 else "Windows 10"
        except Exception:
            return "Windows"
    return sys.platform.capitalize() + " (test mode)"


# ---------------------------------------------------------------- RAM modules (SMBIOS)
MEM_TYPES = {0x12: "DDR", 0x13: "DDR2", 0x18: "DDR3", 0x1A: "DDR4", 0x1B: "LPDDR", 0x1C: "LPDDR2",
             0x1D: "LPDDR3", 0x1E: "LPDDR4", 0x20: "HBM", 0x21: "HBM2", 0x22: "DDR5", 0x23: "LPDDR5",
             0x24: "HBM3"}
NOT_RAM = {0x09, 0x0A, 0x0B, 0x0C}   # flash, EEPROM, FEPROM, EPROM entries are not RAM


def read_smbios_table():
    """The machine's SMBIOS table (hardware inventory), or None. No admin needed."""
    if IS_WIN:
        try:
            k = ctypes.windll.kernel32
            k.GetSystemFirmwareTable.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]
            k.GetSystemFirmwareTable.restype = ctypes.c_uint32
            sig = struct.unpack(">I", b"RSMB")[0]
            n = k.GetSystemFirmwareTable(sig, 0, None, 0)
            if not n:
                return None
            buf = ctypes.create_string_buffer(n)
            if k.GetSystemFirmwareTable(sig, 0, buf, n) != n:
                return None
            raw = buf.raw
            length = struct.unpack_from("<I", raw, 4)[0]
            return raw[8:8 + length]
        except Exception:
            return None
    try:  # Linux, for testing
        with open("/sys/firmware/dmi/tables/DMI", "rb") as f:
            return f.read()
    except OSError:
        return None


def parse_memory(table):
    """SMBIOS type 17 (memory device) entries -> {"slots": n, "modules": [...]} or None."""
    if not table:
        return None
    i, devices = 0, []
    while i + 4 <= len(table):
        t, ln = table[i], table[i + 1]
        if ln < 4 or i + ln > len(table):
            break
        fmt = table[i:i + ln]
        end = table.find(b"\x00\x00", i + ln)
        if end < 0:
            break
        block = table[i + ln:end]
        strings = block.split(b"\x00") if block else []

        def text(off):
            if off >= ln or fmt[off] == 0 or fmt[off] > len(strings):
                return ""
            return strings[fmt[off] - 1].decode("ascii", "replace").strip()

        if t == 17 and ln >= 0x15 and fmt[0x12] not in NOT_RAM:
            raw = struct.unpack_from("<H", fmt, 0x0C)[0]
            if raw == 0:
                mb = 0                                     # empty slot
            elif raw == 0xFFFF:
                mb = None                                  # unknown
            elif raw == 0x7FFF and ln >= 0x20:
                mb = struct.unpack_from("<I", fmt, 0x1C)[0] & 0x7FFFFFFF
            elif raw & 0x8000:
                mb = (raw & 0x7FFF) // 1024                # size given in KB
            else:
                mb = raw
            speed = None
            if ln >= 0x22:                                 # configured (actual running) speed
                cs = struct.unpack_from("<H", fmt, 0x20)[0]
                speed = cs if cs not in (0, 0xFFFF) else None
            if speed is None and ln >= 0x17:
                sp = struct.unpack_from("<H", fmt, 0x15)[0]
                speed = sp if sp not in (0, 0xFFFF) else None
            devices.append({"slot": text(0x10), "mb": mb, "type": MEM_TYPES.get(fmt[0x12]),
                            "speed": speed, "maker": text(0x17), "part": text(0x1A)})
        if t == 127:
            break
        i = end + 2
    if not devices:
        return None
    return {"slots": len(devices), "modules": devices}


# ---------------------------------------------------------------- battery health
class _GUID(ctypes.Structure):
    _fields_ = [("Data1", ctypes.c_uint32), ("Data2", ctypes.c_uint16), ("Data3", ctypes.c_uint16),
                ("Data4", ctypes.c_ubyte * 8)]


class _SPDID(ctypes.Structure):   # SP_DEVICE_INTERFACE_DATA
    _fields_ = [("cbSize", ctypes.c_uint32), ("InterfaceClassGuid", _GUID), ("Flags", ctypes.c_uint32),
                ("Reserved", ctypes.c_size_t)]


class _BQI(ctypes.Structure):     # BATTERY_QUERY_INFORMATION
    _fields_ = [("BatteryTag", ctypes.c_uint32), ("InformationLevel", ctypes.c_int32), ("AtRate", ctypes.c_int32)]


class _BI(ctypes.Structure):      # BATTERY_INFORMATION
    _fields_ = [("Capabilities", ctypes.c_uint32), ("Technology", ctypes.c_ubyte), ("Reserved", ctypes.c_ubyte * 3),
                ("Chemistry", ctypes.c_ubyte * 4), ("DesignedCapacity", ctypes.c_uint32),
                ("FullChargedCapacity", ctypes.c_uint32), ("DefaultAlert1", ctypes.c_uint32),
                ("DefaultAlert2", ctypes.c_uint32), ("CriticalBias", ctypes.c_uint32), ("CycleCount", ctypes.c_uint32)]


IOCTL_BATTERY_QUERY_TAG, IOCTL_BATTERY_QUERY_INFORMATION = 0x294040, 0x294044
BATTERY_CAPACITY_RELATIVE = 0x40000000


def battery_health_from(bi):
    """BATTERY_INFORMATION -> dict, or None when capacities are missing or relative."""
    if bi.Capabilities & BATTERY_CAPACITY_RELATIVE or not bi.DesignedCapacity or not bi.FullChargedCapacity:
        return None
    return {"health_pct": round(bi.FullChargedCapacity * 100 / bi.DesignedCapacity),
            "design_mwh": int(bi.DesignedCapacity), "full_mwh": int(bi.FullChargedCapacity),
            "cycles": int(bi.CycleCount) or None}      # 0 = the battery doesn't report cycles


def read_battery_health():
    """Design vs full-charge capacity and cycle count from the battery driver. No admin needed."""
    if not IS_WIN:
        return None
    try:
        sa = ctypes.WinDLL("setupapi.dll")
        k32 = ctypes.WinDLL("kernel32.dll")
        vp, u32 = ctypes.c_void_p, ctypes.c_uint32
        sa.SetupDiGetClassDevsW.argtypes = [ctypes.POINTER(_GUID), ctypes.c_wchar_p, vp, u32]
        sa.SetupDiGetClassDevsW.restype = vp
        sa.SetupDiEnumDeviceInterfaces.argtypes = [vp, vp, ctypes.POINTER(_GUID), u32, ctypes.POINTER(_SPDID)]
        sa.SetupDiGetDeviceInterfaceDetailW.argtypes = [vp, ctypes.POINTER(_SPDID), vp, u32, ctypes.POINTER(u32), vp]
        sa.SetupDiDestroyDeviceInfoList.argtypes = [vp]
        k32.CreateFileW.argtypes = [ctypes.c_wchar_p, u32, u32, vp, u32, u32, vp]
        k32.CreateFileW.restype = vp
        k32.DeviceIoControl.argtypes = [vp, u32, vp, u32, vp, u32, ctypes.POINTER(u32), vp]
        k32.CloseHandle.argtypes = [vp]
        invalid = ctypes.c_void_p(-1).value
        guid = _GUID(0x72631E54, 0x78A4, 0x11D0, (ctypes.c_ubyte * 8)(0xBC, 0xF7, 0x00, 0xAA, 0x00, 0xB7, 0xB3, 0x2A))
        hdev = sa.SetupDiGetClassDevsW(ctypes.byref(guid), None, None, 0x02 | 0x10)  # present, interfaces
        if not hdev or hdev == invalid:
            return None
        try:
            for idx in range(4):
                did = _SPDID()
                did.cbSize = ctypes.sizeof(_SPDID)
                if not sa.SetupDiEnumDeviceInterfaces(hdev, None, ctypes.byref(guid), idx, ctypes.byref(did)):
                    break
                need = u32(0)
                sa.SetupDiGetDeviceInterfaceDetailW(hdev, ctypes.byref(did), None, 0, ctypes.byref(need), None)
                if not need.value:
                    continue
                buf = ctypes.create_string_buffer(need.value)
                struct.pack_into("<I", buf, 0, 8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6)
                if not sa.SetupDiGetDeviceInterfaceDetailW(hdev, ctypes.byref(did), buf, need, None, None):
                    continue
                path = ctypes.wstring_at(ctypes.addressof(buf) + 4)
                h = k32.CreateFileW(path, 0xC0000000, 3, None, 3, 0x80, None)   # read/write, shared, existing
                if not h or h == invalid:
                    continue
                try:
                    wait, tag, ret = u32(0), u32(0), u32(0)
                    if not k32.DeviceIoControl(h, IOCTL_BATTERY_QUERY_TAG, ctypes.byref(wait), 4,
                                               ctypes.byref(tag), 4, ctypes.byref(ret), None) or not tag.value:
                        continue
                    q, bi = _BQI(tag.value, 0, 0), _BI()    # level 0 = BatteryInformation
                    if k32.DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, ctypes.byref(q), ctypes.sizeof(q),
                                           ctypes.byref(bi), ctypes.sizeof(bi), ctypes.byref(ret), None):
                        return battery_health_from(bi)
                finally:
                    k32.CloseHandle(h)
        finally:
            sa.SetupDiDestroyDeviceInfoList(hdev)
    except Exception:
        return None
    return None


# ---------------------------------------------------------------- Android phone over USB
def find_adb():
    """adb.exe from Google's Platform Tools: a 'platform-tools' folder next to app.py, or on PATH."""
    for name in ("adb.exe", "adb"):
        c = os.path.join(CONFIG_DIR, "platform-tools", name)
        if os.path.isfile(c):
            return c
    return shutil.which("adb")


def _quiet_run(cmd, timeout=8):
    kw = {"capture_output": True, "text": True, "timeout": timeout}
    if IS_WIN:
        kw["creationflags"] = 0x08000000   # CREATE_NO_WINDOW: no console flashing
    return subprocess.run(cmd, **kw)


class PhoneLink:
    """Makes http://127.0.0.1:8765 on a USB-connected Android phone reach this laptop's page
    ("adb reverse"). Traffic stays on the USB cable; nothing listens on the network."""

    def __init__(self):
        self.adb = find_adb()
        self.linked = set()
        self.state = "no adb" if not self.adb else "no phone"

    def run(self):
        while self.adb:
            try:
                lines = _quiet_run([self.adb, "devices"]).stdout.splitlines()[1:]
                ready = {l.split("\t")[0] for l in lines if l.strip().endswith("\tdevice")}
                waiting = any(l.strip().endswith("\tunauthorized") for l in lines)
                for sn in ready - self.linked:
                    if _quiet_run([self.adb, "-s", sn, "reverse", f"tcp:{PORT}", f"tcp:{PORT}"]).returncode == 0:
                        self.linked.add(sn)
                self.linked &= ready
                self.state = ("connected" if self.linked else
                              "tap Allow on the phone" if waiting else "no phone")
            except Exception:
                self.state = "adb error"
            time.sleep(ADB_EVERY)


PHONE = None


# ---------------------------------------------------------------- media (play/pause, now playing)
# Windows media keys: the same as the play/pause/next/volume keys on a keyboard. Windows hands them to
# whatever is playing (YouTube in Chrome/Edge, Spotify, Media Player, VLC...). No admin needed.
VK = {"prev": 0xB1, "play_pause": 0xB3, "next": 0xB0, "vol_down": 0xAE, "mute": 0xAD, "vol_up": 0xAF}
MEDIA_ACTIONS = frozenset(VK)            # the only actions the page may ask for
PLAYBACK = {0: "closed", 1: "opened", 2: "changing", 3: "stopped", 4: "playing", 5: "paused"}
APP_NAMES = (("msedge", "Edge"), ("chrome", "Chrome"), ("firefox", "Firefox"), ("brave", "Brave"),
             ("opera", "Opera"), ("spotify", "Spotify"), ("vlc", "VLC"), ("zunemusic", "Media Player"),
             ("zunevideo", "Films & TV"), ("mediaplayer", "Media Player"), ("itunes", "iTunes"))


def press_media_key(action):
    if not IS_WIN:
        return False
    vk = VK[action]
    user32 = ctypes.windll.user32
    user32.keybd_event(vk, 0, 0x1, 0)          # KEYEVENTF_EXTENDEDKEY
    user32.keybd_event(vk, 0, 0x1 | 0x2, 0)    # ... | KEYEVENTF_KEYUP
    return True


def app_label(aumid):
    """'Chrome', 'MSEdge', 'Spotify.exe', 'Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic' -> a short name."""
    low = (aumid or "").lower()
    for key, name in APP_NAMES:
        if key in low:
            return name
    tail = re.split(r"[!\\/]", aumid or "")[-1]
    tail = re.sub(r"\.exe$", "", tail, flags=re.I).strip()
    return tail[:40] or None


class Media:
    """Now playing (title, artist, app, playing/paused) from Windows' media controls, plus the six buttons.
    The title needs the 'winrt-Windows.Media.Control' package; without it the buttons still work."""

    def __init__(self, sampler):
        self.sampler = sampler
        self.q = queue.Queue(maxsize=20)
        self.mgr = None
        self.titles = False
        self.note = "starting" if IS_WIN else "not available"
        self.view = None

    def command(self, action):
        if not isinstance(action, str) or action not in MEDIA_ACTIONS:
            return False
        try:
            self.q.put_nowait(action)
        except queue.Full:
            return False
        return True

    def _connect(self):
        try:
            import winrt.runtime as rt
            try:
                rt.init_apartment(rt.MTA)
            except Exception:
                pass                       # already set up for this thread
            from winrt.windows.media.control import GlobalSystemMediaTransportControlsSessionManager as M
            self.mgr = M.request_async().get()
            self.titles, self.note = True, ""
        except ImportError:
            self.note = "song title needs the winrt package (restart run.bat to install it)"
        except Exception:
            self.note = "song title not available"

    def _do(self, action):
        s = None
        if self.mgr is not None and action in ("prev", "play_pause", "next"):
            try:
                s = self.mgr.get_current_session()
                if s is not None:
                    op = {"prev": s.try_skip_previous_async, "play_pause": s.try_toggle_play_pause_async,
                          "next": s.try_skip_next_async}[action]
                    op().get()
                    return
            except Exception:
                pass
        press_media_key(action)

    def _read(self):
        base = {"titles": self.titles, "note": self.note, "app": None, "title": None, "artist": None, "state": None}
        if self.mgr is None:
            return base
        try:
            s = self.mgr.get_current_session()
            if s is None:
                return dict(base, note="nothing playing")
            info = s.get_playback_info()
            props = s.try_get_media_properties_async().get()
            return dict(base, app=app_label(s.source_app_user_model_id),
                        title=(props.title or None) if props else None,
                        artist=(props.artist or None) if props else None,
                        state=PLAYBACK.get(int(info.playback_status)) if info else None)
        except Exception:
            return dict(base, note="song title not available")

    def run(self):
        if IS_WIN:
            self._connect()
        last = 0.0
        while True:
            try:
                action = self.q.get(timeout=0.5)
            except queue.Empty:
                action = None
            if action:
                try:
                    self._do(action)
                except Exception:
                    pass
                time.sleep(0.3)            # let the player update before reading it again
            active = self.sampler.active()
            if action or (active and time.time() - last >= MEDIA_EVERY):
                self.view, last = self._read(), time.time()
            elif not active:
                self.view = None           # page closed: never show an old title when it reopens

    def get(self):
        return self.view or {"titles": self.titles, "note": self.note if self.note != "" else "reading…",
                             "app": None, "title": None, "artist": None, "state": None, "loading": True}


MEDIA = None


# ---------------------------------------------------------------- USB panel (ESP32-S3 + 3.5" screen)
# Sends one short text line per second to the panel sketch in panel/status_panel. The panel is found
# by Espressif's USB vendor ID, so nothing has to be configured. Needs the pyserial package.
ESPRESSIF_VID = 0x303A
PANEL_EVERY = 1.0


def _ascii(v, n):
    """Plain ASCII for the panel's fonts; '|' and '=' are field separators."""
    t = "" if v is None else str(v)
    t = t.encode("ascii", "ignore").decode().replace("|", "/").replace("=", "-")
    return " ".join(t.split())[:n]


def _bat_word(state):
    s = (state or "").lower()
    if "not charging" in s:
        return "Plugged in"
    if "charging" in s:
        return "Charging"
    if "full" in s:
        return "Full"
    if "battery" in s:
        return "On battery"
    return ""


def panel_line(d):
    def num(v, fmt="{:.0f}"):
        return "" if v is None else fmt.format(v)
    cpu, ram, net = d.get("cpu") or {}, d.get("ram") or {}, d.get("net") or {}
    bat, gpu, m = d.get("battery") or {}, d.get("gpu") or {}, d.get("media") or {}
    disks = d.get("disks") or []
    c = next((x for x in disks if str(x.get("label", "")).startswith("C:")), disks[0] if disks else {})
    title = _ascii(m.get("title"), 70)
    if m.get("title") and not title:
        title = "(title not in Latin letters)"
    fields = [
        ("host", _ascii(d.get("host"), 20)), ("time", time.strftime("%H:%M")), ("epoch", str(int(time.time()))),
        ("cpu", num(cpu.get("total"))), ("ram", num(ram.get("pct"))),
        ("ramu", num(ram.get("used_gb"), "{:.1f}")), ("ramt", num(ram.get("total_gb"), "{:.0f}")),
        ("dn", num(net.get("dn"), "{:.1f}")), ("up", num(net.get("up"), "{:.1f}")),
        ("inet", num(net.get("inet_ms"))),
        ("inetok", "1" if net.get("inet_ms") is not None else ("0" if net.get("inet_note") in ("no reply", "not connected") else "")),
        ("disk", num(c.get("pct")) if c else ""),
        ("gpu", num(gpu.get("pct"))),
        ("bat", num(bat.get("pct")) if bat.get("present") else ""),
        ("batst", _bat_word(bat.get("state")) if bat.get("present") else ""),
        ("mapp", _ascii(m.get("app"), 16)), ("mt", title), ("ma", _ascii(m.get("artist"), 40)),
        ("ms", _ascii(m.get("state"), 10)),
    ]
    if WEATHER:
        fields += WEATHER.fields()
    if RATES:
        fields += RATES.fields()
    return "S|" + "|".join(f"{k}={v}" for k, v in fields) + "\n"


class Weather:
    """Weather for the panel's city from Open-Meteo (free, no account or key). The panel tells us its
    location ('L|lat=..|lng=..'); we fetch every 15 minutes, and only while the panel is connected."""
    URL = ("https://api.open-meteo.com/v1/forecast?latitude={lat:.4f}&longitude={lng:.4f}"
           "&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code"
           "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
           "&timezone=auto&forecast_days=3")
    EVERY = 15 * 60

    def __init__(self):
        self.loc = None
        self.line = ""
        self.at = 0
        self.tried = 0.0

    def set_location(self, text):
        try:
            parts = dict(kv.split("=", 1) for kv in text.split("|")[1:])
            lat, lng = float(parts["lat"]), float(parts["lng"])
        except (ValueError, KeyError):
            return
        if -90 <= lat <= 90 and -180 <= lng <= 180:
            self.loc = (lat, lng)

    def fields(self):
        if not self.line or time.time() - self.at > 3 * 3600:
            return []
        return [("w", self.line), ("wat", str(int(self.at)))]

    def _fetch(self):
        import urllib.request
        lat, lng = self.loc
        req = urllib.request.Request(self.URL.format(lat=lat, lng=lng), headers={"User-Agent": "SystemStatus/" + VERSION})
        with urllib.request.urlopen(req, timeout=10) as r:
            j = json.loads(r.read(200_000).decode("utf-8"))
        cur, day = j["current"], j["daily"]

        def n(v, fmt="{:.1f}"):
            return fmt.format(v) if isinstance(v, (int, float)) else "-1"
        rain = (day.get("precipitation_probability_max") or [None])[0]
        head = ",".join([n(cur["temperature_2m"]), n(cur["apparent_temperature"]),
                         n(cur["relative_humidity_2m"], "{:.0f}"), n(cur["wind_speed_10m"]),
                         n(cur["weather_code"], "{:.0f}"), n(rain, "{:.0f}")])
        days = [",".join([n(day["temperature_2m_max"][i], "{:.0f}"), n(day["temperature_2m_min"][i], "{:.0f}"),
                          n(day["weather_code"][i], "{:.0f}")]) for i in range(3)]
        self.line = ";".join([head] + days)
        self.at = time.time()

    def run(self):
        while True:
            busy = PANEL is not None and PANEL.state.startswith("connected")
            if busy and self.loc and time.time() - self.at > self.EVERY and time.time() - self.tried > 120:
                self.tried = time.time()
                try:
                    self._fetch()
                except Exception:
                    pass        # no internet or the service is down: the panel just skips the weather screen
            time.sleep(10)


WEATHER = None


class Rates:
    """US dollar to rupee (mid-market) from ExchangeRate-API, for the panel's dollar screen. The key is read
    from panel/status_panel/secrets.h (RATE_API_KEY), the same git-ignored file the board uses, so it is
    kept in one place and never in the page or the repo. Their free plan updates once a day, so we only
    fetch when they say a new rate is due (at most once an hour), and only while the panel is connected."""
    URL = "https://v6.exchangerate-api.com/v6/{key}/latest/USD"

    def __init__(self):
        self.key = self._read_key()
        self.pkr = 0.0
        self.at = 0          # when ExchangeRate-API last updated the rate (unix time)
        self.next_due = 0.0
        self.tried = 0.0

    @staticmethod
    def _read_key():
        path = os.path.join(CONFIG_DIR, "panel", "status_panel", "secrets.h")
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                m = re.search(r'^\s*#define\s+RATE_API_KEY\s+"([A-Za-z0-9]+)"', f.read(), re.M)
            return m.group(1) if m else ""
        except OSError:
            return ""

    def fields(self):
        if not self.pkr:
            return []
        return [("usd", f"{self.pkr:.4f},{int(self.at)}")]

    def _fetch(self):
        import urllib.request
        req = urllib.request.Request(self.URL.format(key=self.key), headers={"User-Agent": "SystemStatus/" + VERSION})
        with urllib.request.urlopen(req, timeout=10) as r:
            j = json.loads(r.read(100_000).decode("utf-8"))
        if j.get("result") != "success":
            raise ValueError(j.get("error-type", "failed"))   # never print the URL: it holds the key
        pkr = float(j["conversion_rates"]["PKR"])
        if not 50 < pkr < 2000:
            raise ValueError("rate out of range")
        self.pkr, self.at = pkr, int(j.get("time_last_update_unix", time.time()))
        self.next_due = float(j.get("time_next_update_unix", time.time() + 6 * 3600))
        print(f"Dollar rate: {pkr:.2f} sent to the panel")

    def run(self):
        if not self.key:
            print("Dollar rate: no RATE_API_KEY in panel/status_panel/secrets.h, so no dollar screen")
            return
        print("Dollar rate: key found, fetching once the panel is connected")
        while True:
            busy = PANEL is not None and PANEL.state.startswith("connected")
            now = time.time()
            if busy and now >= self.next_due and now - self.tried > 3600:
                self.tried = now
                try:
                    self._fetch()
                except Exception as e:
                    print("Dollar rate: could not update (" + type(e).__name__ + ")")
            time.sleep(10)


RATES = None


# Pictures, Ayah and Hadith cards and GIFs for the panel. Put files in the four folders under
# panel\content; while the panel is connected this copies them into the board's storage over the
# USB cable (and deletes there what was deleted here). No Arduino upload. Needs Pillow.
#   photos  any JPG/PNG/WEBP/BMP: cropped to fill 480 x 320 (name ending in -fit: whole picture shown)
#   ayah    Ayah cards (480 x 320 JPG, only cards that have been approved)
#   hadith  Hadith cards (same)
#   gifs    GIFs: made smaller if bigger than 480 x 320
# If the board runs out of room, Ayah and Hadith cards go first, then GIFs, then pictures.
CONTENT_DIR = os.path.join(CONFIG_DIR, "panel", "content")
CONTENT_KINDS = (("ayah", "a"), ("hadith", "h"), ("gifs", "g"), ("photos", "p"))   # this order when room is short
PIC_EXTS = {".jpg", ".jpeg", ".png", ".webp", ".bmp"}
SCREEN_W, SCREEN_H = 480, 320


def _cover(img, w, h):
    from PIL import Image, ImageOps
    return ImageOps.fit(img, (w, h), Image.LANCZOS, centering=(0.5, 0.5))


def _fit_backdrop(img, w, h):
    """Whole picture in the middle; plain edges are extended, others get a blurred darker copy behind."""
    from PIL import Image, ImageEnhance, ImageFilter, ImageStat
    wide = img.width / img.height > w / h
    edges = [img.crop((0, 0, img.width, 6)), img.crop((0, img.height - 6, img.width, img.height))] if wide \
        else [img.crop((0, 0, 6, img.height)), img.crop((img.width - 6, 0, img.width, img.height))]
    if all(max(ImageStat.Stat(e).stddev) < 12 for e in edges):
        back = Image.new("RGB", (w, h), edges[0].resize((1, 1), Image.BOX).getpixel((0, 0)))
    else:
        back = _cover(img, w // 4, h // 4).filter(ImageFilter.GaussianBlur(4)).resize((w, h), Image.BILINEAR)
        back = ImageEnhance.Brightness(back).enhance(0.55)
    front = img.copy()
    front.thumbnail((w, h), Image.LANCZOS)
    back.paste(front, ((w - front.width) // 2, (h - front.height) // 2))
    return back


def _jpg(img):
    from io import BytesIO
    buf = BytesIO()
    # Baseline JPG (not progressive): the board's decoder only reads baseline.
    img.save(buf, "JPEG", quality=85, optimize=True, progressive=False, subsampling="4:2:0")
    return buf.getvalue()


def _prepare(kind, path):
    """The bytes to put on the board, or None if the file can't be used."""
    from io import BytesIO
    from PIL import Image, ImageOps, ImageSequence
    with open(path, "rb") as f:
        raw = f.read()
    img = Image.open(BytesIO(raw))
    if kind == "gifs":
        if img.format != "GIF":
            return None
        k = min(SCREEN_W / img.width, SCREEN_H / img.height, 1.0)
        if k >= 1.0:
            return raw                                   # already fits: send as it is
        size = (max(1, round(img.width * k)), max(1, round(img.height * k)))
        frames, durs = [], []
        for fr in ImageSequence.Iterator(img):
            frames.append(fr.convert("RGB").resize(size, Image.LANCZOS))
            durs.append(fr.info.get("duration", 50))
        buf = BytesIO()
        frames[0].save(buf, "GIF", save_all=True, append_images=frames[1:], duration=durs, loop=0, optimize=True)
        return buf.getvalue()
    # cards: a 480 x 320 baseline JPG goes as it is (no second compression of the text)
    if kind in ("ayah", "hadith") and img.format == "JPEG" and img.size == (SCREEN_W, SCREEN_H) \
            and not img.info.get("progressive") and not img.info.get("progression"):
        return raw
    img = ImageOps.exif_transpose(img).convert("RGB")
    fit = kind != "photos" or os.path.splitext(os.path.basename(path))[0].lower().endswith("-fit")
    return _jpg(_fit_backdrop(img, SCREEN_W, SCREEN_H) if fit else _cover(img, SCREEN_W, SCREEN_H))


class PanelFiles:
    CHUNK = 768                 # bytes per line (1 KB of base64): the board answers each one
    CHECK_EVERY = 10.0          # look at the folders this often while the panel is connected

    def __init__(self):
        self.cache = {}         # path -> (mtime, size, board name, bytes)
        self.seen = None        # folder contents at the last good sync on this connection
        self.next_check = 0.0
        self.warned = False
        self.state = ""
        for kind, _ in CONTENT_KINDS:
            try:
                os.makedirs(os.path.join(CONTENT_DIR, kind), exist_ok=True)
            except OSError:
                pass

    def reset(self):
        """New connection: check the board's storage again straight away."""
        self.seen = None
        self.next_check = 0.0

    def _listing(self):
        out = []
        for kind, _ in CONTENT_KINDS:
            folder = os.path.join(CONTENT_DIR, kind)
            try:
                names = sorted(os.listdir(folder), key=str.lower)
            except OSError:
                continue
            for n in names:
                p = os.path.join(folder, n)
                ext = os.path.splitext(n)[1].lower()
                if not os.path.isfile(p) or n.startswith("."):
                    continue
                if (kind == "gifs" and ext != ".gif") or (kind != "gifs" and ext not in PIC_EXTS):
                    continue
                st = os.stat(p)
                out.append((kind, p, st.st_mtime_ns, st.st_size))
        return out

    def _plan(self, listing):
        """[(board path, bytes)] in the order of CONTENT_KINDS, and the files that couldn't be read."""
        import hashlib
        letter = dict(CONTENT_KINDS)
        plan, bad, count = [], [], {}
        for kind, p, mt, sz in listing:
            c = self.cache.get(p)
            if not c or c[0] != mt or c[1] != sz:
                try:
                    data = _prepare(kind, p)
                except Exception:
                    data = None
                if not data:
                    bad.append(os.path.basename(p))
                    continue
                c = self.cache[p] = (mt, sz, hashlib.sha1(data).hexdigest()[:8], data)
            count[kind] = count.get(kind, 0) + 1
            ext = "gif" if kind == "gifs" else "jpg"
            # number = place in name order; the hash makes a changed file a new name, so it is sent again
            plan.append((f"/{letter[kind]}/{count[kind]:03d}-{c[2]}.{ext}", c[3]))
        return plan, bad

    def due(self):
        return time.monotonic() >= self.next_check

    def sync(self, link, ser):
        """Make the board's storage match the folders. Returns False if the link failed."""
        self.next_check = time.monotonic() + self.CHECK_EVERY
        listing = self._listing()
        if self.seen == listing:
            return True
        try:
            import PIL  # noqa: F401
        except ImportError:
            if not self.warned:
                print("Panel files: needs Pillow (close and start run.bat again to install it)")
                self.warned = True
            return True
        plan, bad = self._plan(listing)
        for n in bad:
            print(f"Panel files: can't read {n} - skipped")

        lines = link.ask(ser, "Q|", until="Z|end", timeout=10)
        if not lines or not lines[-1].startswith("Z|end|"):
            print("Panel files: the board didn't answer (is the new status_panel uploaded?)")
            self.next_check = time.monotonic() + 60
            return True
        on_board = {}
        for l in lines[:-1]:
            parts = l.split("|")
            if len(parts) == 4 and parts[1] == "f":
                on_board[parts[2]] = int(parts[3] or 0)
        end = lines[-1].split("|")
        total = int(end[3]) if len(end) > 3 and end[3].isdigit() else 0

        # Room: LittleFS stores in 4 KB blocks, plus one block per file; keep some space spare.
        def cost(n):
            return (n + 4095) // 4096 * 4096 + 4096
        room = int(total * 0.9) - 4 * 4096
        keep, left_out = {}, []
        used = 0
        for path, data in plan:
            if used + cost(len(data)) <= room:
                keep[path] = data
                used += cost(len(data))
            else:
                left_out.append(path)

        deleted = 0
        for path in on_board:
            if path not in keep or on_board[path] != len(keep[path]):
                if link.ask_one(ser, f"X|{path}") != "Z|ok":
                    return False
                deleted += 1
        to_send = [(p, d) for p, d in keep.items() if on_board.get(p) != len(d)]
        if to_send:
            print(f"Panel files: sending {len(to_send)} file(s) to the panel ...")
        sent = 0
        for path, data in to_send:
            if not self._send(link, ser, path, data):
                print(f"Panel files: sending {path} failed - will try again")
                link.ask_one(ser, "R|")
                return False
            sent += 1
        if sent or deleted:
            link.ask_one(ser, "R|")
        kinds = {"a": "ayah", "h": "hadith", "g": "GIFs", "p": "pictures"}
        have = {}
        for p in keep:
            have[p[1]] = have.get(p[1], 0) + 1
        summary = ", ".join(f"{have.get(k, 0)} {kinds[k]}" for k in "pahg")
        print(f"Panel files: up to date ({summary}; {used // 1024} KB of about {room // 1024} KB)"
              + (f", {sent} sent" if sent else "") + (f", {deleted} removed" if deleted else ""))
        if left_out:
            print(f"Panel files: no room on the board for {len(left_out)} file(s) - remove some pictures or GIFs")
        self.state = summary
        self.seen = listing
        return True

    def _send(self, link, ser, path, data):
        import base64
        import zlib
        if link.ask_one(ser, f"F|{path}|{len(data)}") != "Z|k|0":
            return False
        for i in range(0, len(data), self.CHUNK):
            piece = data[i:i + self.CHUNK]
            want = f"Z|k|{i + len(piece)}"
            if link.ask_one(ser, "D|" + base64.b64encode(piece).decode("ascii")) != want:
                return False
        return link.ask_one(ser, f"E|{zlib.crc32(data):08x}") == "Z|ok"


FILES = None


class PanelLink:
    def __init__(self, sampler):
        self.sampler = sampler
        self.state = "starting"
        self._rx = b""

    @staticmethod
    def _find():
        from serial.tools import list_ports
        for p in list_ports.comports():
            if p.vid == ESPRESSIF_VID:
                return p.device
        return None

    @staticmethod
    def _handle(line):
        """The panel sends 'B|media=<action>' when a touch pad is pressed. Only the fixed media
        actions are accepted (same list as the page's buttons); anything else is ignored."""
        if line.startswith("B|media=") and MEDIA:
            MEDIA.command(line[len("B|media="):])
        elif line.startswith("L|") and WEATHER:
            WEATHER.set_location(line)

    def _read_buttons(self, ser, buf):
        n = ser.in_waiting
        if n:
            buf += ser.read(n)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            self._handle(line.strip().decode("ascii", "ignore"))
        return buf[-200:]                          # never let a half line grow without limit

    def ask(self, ser, line, until=None, timeout=3.0):
        """Send one file command and return the panel's 'Z|' answer lines: the first one, or all of
        them up to the one starting with `until`. Touch pad lines that arrive meanwhile still work.
        Returns [] if no answer came in time."""
        ser.write((line + "\n").encode("ascii"))
        got, buf = [], self._rx
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            n = ser.in_waiting
            if n:
                buf += ser.read(n)
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                l = raw.strip().decode("ascii", "ignore")
                if not l.startswith("Z|"):
                    self._handle(l)
                    continue
                got.append(l)
                if until is None or l.startswith(until) or l.startswith("Z|err"):
                    self._rx = buf
                    return got
            if not n:
                time.sleep(0.002)
        self._rx = buf[-2000:]
        return []

    def ask_one(self, ser, line):
        r = self.ask(ser, line)
        return r[0] if r else ""

    def run(self):
        try:
            import serial
        except ImportError:
            self.state = "needs pyserial (restart run.bat)"
            return
        ser = None
        buf = b""
        next_send = 0.0
        while True:
            try:
                if ser is None:
                    buf = b""
                    dev = self._find()
                    if not dev:
                        if self.state != "no panel":
                            print("No USB panel found (is the cable in the board's USB port, not COM?)")
                        self.state = "no panel"
                        time.sleep(3)
                        continue
                    ser = serial.Serial()
                    ser.port, ser.baudrate, ser.timeout, ser.write_timeout = dev, 115200, 0, 1
                    ser.dtr = ser.rts = False          # don't reset the board when opening the port
                    ser.open()
                    self.state = f"connected ({dev})"
                    print(f"USB panel connected on {dev}")
                    self._rx = b""
                    if FILES:
                        FILES.reset()
                        FILES.next_check = time.monotonic() + 2   # let the board answer the first line
                if time.monotonic() >= next_send:
                    d = self.sampler.get()             # counts as a viewer: keeps full readings on
                    if d.get("ok"):
                        ser.write(panel_line(d).encode("ascii", "replace"))
                    next_send = time.monotonic() + PANEL_EVERY
                buf = self._read_buttons(ser, buf)     # touch pads on the panel
                if FILES and FILES.due():
                    self._rx = buf
                    if not FILES.sync(self, ser):      # pictures, cards and GIFs from panel\content
                        FILES.next_check = time.monotonic() + 15
                    buf, self._rx = self._rx, b""
                time.sleep(0.05)
            except Exception as e:
                # unplugged, or the port is in use (Arduino IDE upload / Serial Monitor): try again later
                if self.state != "panel busy or unplugged":
                    print("USB panel disconnected or port busy (close Arduino IDE / Serial Monitor)"
                          f" [{type(e).__name__}: {str(e)[:120]}]")
                self.state = "panel busy or unplugged"
                try:
                    if ser is not None:
                        ser.close()
                except Exception:
                    pass
                ser = None
                time.sleep(3)


PANEL = None


def _volume_label(root):
    buf = ctypes.create_unicode_buffer(261)
    ok = ctypes.windll.kernel32.GetVolumeInformationW(root, buf, 261, None, None, None, None, 0)
    return buf.value.strip() if ok else ""


def list_drives():
    """Every local hard disk / SSD partition (C:, D:, E: ...), found again on each check so new drives
    appear by themselves. USB sticks, DVD drives and network drives are left out."""
    if not IS_WIN:   # only for testing the code off Windows
        return [("/ System", "/")]
    system = (os.environ.get("SystemDrive") or "C:").upper()
    out = []
    try:
        parts = psutil.disk_partitions(all=False)
    except Exception:
        return [(f"{system} System", system + "\\")]
    for p in parts:
        if "fixed" not in (p.opts or "").lower():
            continue
        root = p.mountpoint or p.device
        letter = root[:2].upper()
        if len(letter) != 2 or letter[1] != ":":
            continue
        name = "System" if letter == system else (_volume_label(root) or "Local Disk")
        out.append((f"{letter} {name[:24]}", root))
    return sorted(out, key=lambda x: x[0])


# ---------------------------------------------------------------- sampler
class Sampler:
    def __init__(self):
        self.lock = threading.Lock()
        self.last_poll = 0.0
        self.snapshot = {"ok": False}
        self.hist = deque(maxlen=60)
        self.me = psutil.Process()
        self.ncpu = psutil.cpu_count() or 1
        self.pdh = Pdh()
        # Same counters Task Manager uses on Windows 10/11 (utility = busy time scaled by clock speed)
        self.pdh.add("util", r"\Processor Information(_Total)\% Processor Utility")
        self.pdh.add("util_each", r"\Processor Information(*)\% Processor Utility")
        self.pdh.add("perf", r"\Processor Information(_Total)\% Processor Performance")
        self.pdh.add("freq", r"\Processor Information(_Total)\Processor Frequency")
        self.pdh.add("gpu", r"\GPU Engine(*)\Utilization Percentage")
        self.pdh.add("idle", r"\PhysicalDisk(_Total)\% Idle Time")
        self.pinger = Pinger()
        self.inet_pinger = Pinger()      # own handle: the internet check runs on its own thread
        self.iface, self.ip, self.gw = None, None, None
        self.ping_ms, self.ping_note = None, "not available"
        self.inet_ms, self.inet_note = None, "not checked yet"
        self.memory = parse_memory(read_smbios_table())   # hardware: read once
        self.bat_health, self._t_bat = None, 0.0
        self.top, self.disks = None, None
        self._t_proc = self._t_disk = 0.0
        self._net_prev = self._disk_prev = None
        psutil.cpu_percent(percpu=True)
        self.me.cpu_percent()
        self.pdh.collect()

    def active(self):
        return time.time() - self.last_poll < ACTIVE_WINDOW

    # --- slow reads
    def _top_apps(self):
        groups = {}
        for p in psutil.process_iter(["pid", "name", "memory_info"]):
            try:
                info = p.info
                if info["pid"] == 0 or not info["name"] or info["memory_info"] is None:
                    continue
                key = info["name"].lower()
                g = groups.setdefault(key, [0, 0, info["name"]])
                g[0] += info["memory_info"].rss
                g[1] += 1
            except Exception:
                continue
        out = []
        for key, (rss, n, raw) in sorted(groups.items(), key=lambda kv: -kv[1][0])[:5]:
            name = FRIENDLY.get(key, raw[:-4] if raw.lower().endswith(".exe") else raw)
            out.append({"name": name, "procs": n, "gb": round(rss / 1024 ** 3, 2)})
        return out

    def _disk_sizes(self):
        res = []
        for label, path in list_drives():
            try:
                u = psutil.disk_usage(path)
                res.append({"label": label, "used_gb": round(u.used / 1e9), "total_gb": round(u.total / 1e9),
                            "pct": round(u.percent, 1)})
            except Exception:
                res.append({"label": label, "used_gb": None, "total_gb": None, "pct": None})
        return res

    # --- 1-second loop
    def tick(self, dt):
        now = time.time()
        act = self.active()
        self.pdh.collect()

        per = psutil.cpu_percent(percpu=True)      # fallback: classic "% Processor Time"
        total = round(sum(per) / len(per), 1) if per else None
        util = self.pdh.value("util", nocap=True)
        if util is not None:                         # match Task Manager (capped at 100 like it)
            total = round(min(100.0, util), 1)
            each = self.pdh.items("util_each") or []
            cores = []
            for name, v in each:
                g, _, c = name.partition(",")
                if g.isdigit() and c.isdigit():          # skip "_Total" and "0,_Total"
                    cores.append(((int(g), int(c)), round(min(100.0, v), 1)))
            if len(cores) == len(per):
                per = [v for _, v in sorted(cores)]

        mhz = None
        perf, freq = self.pdh.value("perf", nocap=True), self.pdh.value("freq")
        if perf is not None and freq:
            mhz = round(freq * perf / 100)

        # network: speed of the interface that carries the default route
        dn = up = None
        try:
            nics = psutil.net_io_counters(pernic=True)
            if self.iface and self.iface in nics:
                c = nics[self.iface]
                cur = (self.iface, c.bytes_recv, c.bytes_sent)
            else:
                rx = sum(v.bytes_recv for k, v in nics.items() if "loopback" not in k.lower() and k != "lo")
                tx = sum(v.bytes_sent for k, v in nics.items() if "loopback" not in k.lower() and k != "lo")
                cur = ("*", rx, tx)
            p = self._net_prev
            if p and p[0] == cur[0] and dt > 0:
                dn = max(0.0, (cur[1] - p[1]) * 8 / 1e6 / dt)
                up = max(0.0, (cur[2] - p[2]) * 8 / 1e6 / dt)
            self._net_prev = cur
        except Exception:
            self._net_prev = None
        self.hist.append([round(dn, 2) if dn is not None else None, round(up, 2) if up is not None else None])

        # disk activity
        rd = wr = None
        try:
            io = psutil.disk_io_counters()
            if io is not None:
                if self._disk_prev and dt > 0:
                    rd = max(0.0, (io.read_bytes - self._disk_prev[0]) / 1e6 / dt)
                    wr = max(0.0, (io.write_bytes - self._disk_prev[1]) / 1e6 / dt)
                self._disk_prev = (io.read_bytes, io.write_bytes)
        except Exception:
            self._disk_prev = None
        idle = self.pdh.value("idle")
        busy = None if idle is None else round(max(0.0, min(100.0, 100 - idle)))

        # GPU: same rule as Task Manager - busiest engine type
        gpu = None
        items = self.pdh.items("gpu")
        if items is not None:
            by_type = {}
            for name, v in items:
                t = name.rsplit("engtype_", 1)[-1] if "engtype_" in name else "other"
                by_type[t] = by_type.get(t, 0.0) + v
            gpu = round(min(100.0, max(by_type.values())), 1) if by_type else 0.0

        if act and now - self._t_proc >= PROC_EVERY:
            self._t_proc = now
            try:
                self.top = self._top_apps()
            except Exception:
                self.top = None
        if act and now - self._t_bat >= BATTERY_HEALTH_EVERY:
            self._t_bat = now
            self.bat_health = read_battery_health()
        if act and now - self._t_disk >= DISK_EVERY:
            self._t_disk = now
            self.disks = self._disk_sizes()

        try:
            vm = psutil.virtual_memory()
            ram = {"used_gb": round((vm.total - vm.available) / 1024 ** 3, 1),
                   "total_gb": round(vm.total / 1024 ** 3, 1), "pct": round(vm.percent, 1)}
        except Exception:
            ram = {"used_gb": None, "total_gb": None, "pct": None}
        ram["top"] = self.top
        ram["hw"] = self.memory

        try:
            nproc = len(psutil.pids())
        except Exception:
            nproc = None
        try:
            uptime = int(time.time() - psutil.boot_time())
        except Exception:
            uptime = None

        try:
            me_cpu = round(self.me.cpu_percent() / self.ncpu, 2)
            me_mb = round(self.me.memory_info().rss / 1024 ** 2)
        except Exception:
            me_cpu = me_mb = None

        snap = {
            "ok": True, "version": VERSION, "ts": now, "host": socket.gethostname(), "os": os_label(),
            "cpu": {"total": total, "per": per, "threads": len(per) if per else None,
                    "mhz": mhz, "procs": nproc, "temp": None},
            "uptime_s": uptime,
            "ram": ram,
            "net": {"iface": self.iface, "ip": self.ip,
                    "dn": None if dn is None else round(dn, 2), "up": None if up is None else round(up, 2),
                    "hist": list(self.hist), "gw": self.gw, "ping_ms": self.ping_ms, "ping_note": self.ping_note,
                    "inet_ms": self.inet_ms, "inet_note": self.inet_note},
            "disks": self.disks,
            "disk_io": {"read_mbs": None if rd is None else round(rd, 1),
                        "write_mbs": None if wr is None else round(wr, 1), "busy_pct": busy},
            "battery": self._battery(act),
            "gpu": None if gpu is None else {"pct": gpu},
            "self": {"cpu": me_cpu, "ram_mb": me_mb},
            "phone": {"state": PHONE.state if PHONE else "no adb"},
            "media": MEDIA.get() if MEDIA else None,
            "panel": {"state": PANEL.state if PANEL else "off"},
        }
        with self.lock:
            self.snapshot = snap

    def _battery(self, act):
        b = read_battery() if act else self.snapshot.get("battery")
        if b and b.get("present"):
            b = dict(b, health=self.bat_health)
        return b

    def run_inet(self):
        """Internet reachability every 5 s while the page is open: ICMP ping first; if a
        firewall blocks ping, a plain TCP connection to port 443 shows whether the internet answers."""
        while True:
            if self.active():
                ms, note = None, "no reply"
                if self.iface is None and self.ip is None:
                    note = "not connected"
                else:
                    for target in INET_TARGETS:
                        ms, n = self.inet_pinger.ping(target, timeout_ms=1500)
                        if ms is not None:
                            note = "ok"
                            break
                    if ms is None:
                        t0 = time.perf_counter()
                        try:
                            with socket.create_connection((INET_TARGETS[0], 443), timeout=2):
                                ms, note = round((time.perf_counter() - t0) * 1000), "ok (tcp)"
                        except OSError:
                            pass
                self.inet_ms, self.inet_note = ms, note
            time.sleep(INET_EVERY)

    def run(self):
        prev = time.monotonic()
        while True:
            time.sleep(max(0.05, 1.0 - (time.monotonic() - prev) % 1.0))
            now = time.monotonic()
            try:
                self.tick(now - prev)
            except Exception as e:  # never let the loop die
                print("sampler error:", e, file=sys.stderr)
            prev = now

    def run_net(self):
        """Interface/gateway refresh every 30 s; gateway ping every 2 s while the page is open."""
        last_iface = 0.0
        while True:
            now = time.time()
            if now - last_iface >= 30 or self.iface is None:
                last_iface = now
                self.iface, self.ip = primary_interface()
                self.gw = default_gateway()
            if self.active() and self.gw:
                self.ping_ms, self.ping_note = self.pinger.ping(self.gw)
            elif not self.gw:
                self.ping_ms, self.ping_note = None, "no gateway"
            time.sleep(PING_EVERY)

    def get(self):
        self.last_poll = time.time()
        with self.lock:
            return self.snapshot


# ---------------------------------------------------------------- web server
def load_page():
    with open(os.path.join(BASE_DIR, "index.html"), "rb") as f:
        return f.read()


class Handler(BaseHTTPRequestHandler):
    sampler = None
    page = b""

    def _send(self, code, body, ctype):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        # Reject requests that don't address us by our local name (blocks DNS-rebinding tricks)
        if self.headers.get("Host", "") not in ALLOWED_HOSTS:
            return self._send(403, b"forbidden", "text/plain")
        path = self.path.split("?", 1)[0]
        if path in ("/", "/index.html"):
            return self._send(200, self.page, "text/html; charset=utf-8")
        if path == "/api/status":
            body = json.dumps(self.sampler.get(), separators=(",", ":")).encode()
            return self._send(200, body, "application/json")
        if path == "/favicon.ico":
            return self._send(204, b"", "image/x-icon")
        return self._send(404, b"not found", "text/plain")

    def do_POST(self):
        # Only our own page may press media keys: right Host, right Origin, and a custom header that a
        # website on another origin can't send without a CORS preflight (which this server never approves).
        if (self.headers.get("Host", "") not in ALLOWED_HOSTS
                or self.headers.get("Origin", "") not in ALLOWED_ORIGINS
                or self.headers.get("X-Laptop-Status", "") != "1"):
            return self._send(403, b"forbidden", "text/plain")
        if self.path.split("?", 1)[0] != "/api/media":
            return self._send(404, b"not found", "text/plain")
        try:
            n = int(self.headers.get("Content-Length", "0"))
            if not 0 < n <= 200:
                raise ValueError
            action = json.loads(self.rfile.read(n)).get("action")
        except (ValueError, AttributeError):
            return self._send(400, b"bad request", "text/plain")
        if not (MEDIA and MEDIA.command(action)):
            return self._send(400, b"unknown action", "text/plain")
        return self._send(200, b'{"ok":true}', "application/json")

    def log_message(self, *args):
        pass  # keep the console quiet


def main():
    open_browser = "--no-browser" not in sys.argv
    url = f"http://{HOST}:{PORT}/"
    try:
        Handler.page = load_page()
    except OSError:
        print("index.html not found next to app.py")
        sys.exit(1)
    try:
        server = ThreadingHTTPServer((HOST, PORT), Handler)
    except OSError:
        print(f"Port {PORT} is already in use - the status screen is probably already running.")
        if open_browser:
            webbrowser.open(url)
        sys.exit(0)
    server.daemon_threads = True
    s = Handler.sampler = Sampler()
    threading.Thread(target=s.run, daemon=True).start()
    threading.Thread(target=s.run_net, daemon=True).start()
    threading.Thread(target=s.run_inet, daemon=True).start()
    global PHONE, MEDIA, PANEL, WEATHER, RATES, FILES
    MEDIA = Media(s)
    threading.Thread(target=MEDIA.run, daemon=True).start()
    WEATHER = Weather()
    threading.Thread(target=WEATHER.run, daemon=True).start()
    RATES = Rates()
    threading.Thread(target=RATES.run, daemon=True).start()
    FILES = PanelFiles()
    PANEL = PanelLink(s)
    threading.Thread(target=PANEL.run, daemon=True).start()
    PHONE = PhoneLink()
    if PHONE.adb:
        threading.Thread(target=PHONE.run, daemon=True).start()
    print(f"System Status v{VERSION} running at {url}  (Ctrl+C to stop)")
    if open_browser:
        threading.Timer(1.0, webbrowser.open, args=(url,)).start()
    try:
        server.serve_forever(poll_interval=0.5)
    except KeyboardInterrupt:
        print("Stopped.")
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
