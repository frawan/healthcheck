// System Status panel - live data from the laptop over USB, plus today's namaz times
//
// Screens: laptop connected (run.bat running) -> system stats and namaz times alternate every 10 s.
//          no laptop -> namaz times only. No laptop and no Wi-Fi time -> "Waiting for the time".
// Time: from the laptop (epoch field), or from the internet over Wi-Fi (optional, see secrets.example.h).
//       The board has no clock battery: after a power cut it needs the laptop or Wi-Fi again.
// Board : ESP32-S3-DevKitC-1 / YD-ESP32-S3 (N8R2 or N16R8)
// Screen: 3.5" ILI9488 SPI 320x480 (KMRTM35018-SPI)
// Library: LovyanGFX
// Wiring: same as panel/hello_panel (see panel/README.md)
//
// The laptop app (app.py) sends one line per second, for example:
//   S|host=MYPC|time=16:30|cpu=23|ram=61|ramu=9.8|ramt=16|dn=12.5|up=1.2|inet=24|disk=54|...
// Empty value = not available. If nothing arrives for 4 seconds the laptop counts as disconnected.
//
// Colours: always use uint16_t (RGB565) for colour variables. LovyanGFX reads uint32_t as RGB888,
// so TFT_RED stored in a uint32_t shows green.

#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include <time.h>
#include <sys/time.h>
#include "prayer.h"

// Optional Wi-Fi (only used to fetch the time). Copy secrets.example.h to secrets.h and fill it in.
// secrets.h is ignored by git, so the password never goes to GitHub.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef WIFI_SSID
#define WIFI_SSID ""
#define WIFI_PASS ""
#endif

// Optional pictures. Put them in panel/photos/ and run panel/tools/make_photos.py,
// which writes photos.h (ignored by git). Without photos.h the panel simply skips pictures.
#if __has_include("photos.h")
#include "photos.h"
#endif
#ifndef PHOTO_COUNT
#define PHOTO_COUNT 0
#endif

// ---------------------------------------------------------------- settings
static const char* CITY = "LAHORE";
static const double LAT = 31.5204, LNG = 74.3587, TZ_HOURS = 5;   // Lahore, Pakistan Standard Time
static const char* TZ_POSIX = "PKT-5";
static const uint32_t SWITCH_MS = 10000;                           // next screen every 10 s

// Declared up here: Arduino adds function prototypes near the top of the sketch,
// and buildCycle(..., Mode*) needs Mode to exist by then.
enum Mode { M_NONE, M_STATUS, M_NAMAZ, M_NOTIME, M_PHOTO };

// Touch pads (TTP223). Each pad is powered from its own pin, so no breadboard is needed.
//   pad:          1 screen   2 media   3 volume
static const int PAD_IO[3]  = {4, 5, 6};      // signal: HIGH while touched
static const int PAD_PWR[3] = {15, 16, 17};   // set HIGH = 3.3 V for the pad's VCC
static const uint32_t HOLD_MS = 1000;         // touch longer than this = "hold"

static const int PIN_SCK = 12, PIN_MOSI = 11, PIN_DC = 9, PIN_CS = 10, PIN_RST = 8;

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9488 _panel;
  lgfx::Bus_SPI _bus;
 public:
  LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 27000000;   // if the screen goes white, check wires; 10000000 is more forgiving
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = PIN_SCK;
      cfg.pin_mosi = PIN_MOSI;
      cfg.pin_miso = -1;
      cfg.pin_dc = PIN_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = PIN_CS;
      cfg.pin_rst = PIN_RST;
      cfg.pin_busy = -1;
      cfg.panel_width = 320;
      cfg.panel_height = 480;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.readable = false;
      cfg.invert = false;
      cfg.rgb_order = false;
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};

LGFX tft;
LGFX_Sprite gauge(&tft);   // 156x156: one gauge
LGFX_Sprite lineS(&tft);   // 480x36: header, song title, artist
LGFX_Sprite rowS(&tft);    // 156x24: one row in the right column
LGFX_Sprite statS(&tft);   // 330x20: playing state + app

// Last drawn values: an area is only redrawn when its text changes (less SPI traffic, no flicker)
String lastHead, lastCpu, lastRam, lastRow[5], lastStat, lastTitle, lastArtist;

uint16_t C_DIM, C_LABEL, C_SOFT, C_TRACK, C_LINE, C_CYAN, C_GREEN, C_AMBER, C_RED;

String rxLine, latest;
bool haveNew = false, waiting = true;
uint32_t lastData = 0;

// ---------------------------------------------------------------- helpers
String val(const String& s, const char* key) {
  String k = String("|") + key + "=";
  int i = s.indexOf(k);
  if (i < 0) return "";
  i += k.length();
  int j = s.indexOf('|', i);
  if (j < 0) j = s.length();
  return s.substring(i, j);
}

uint16_t levelColour(int pct) {
  if (pct >= 85) return C_RED;
  if (pct >= 60) return C_AMBER;
  return C_GREEN;
}

// Arc from a0 to a1 degrees (0 = 3 o'clock, clockwise), split so no single arc passes 360.
void arc(LGFX_Sprite& s, int cx, int cy, int r0, int r1, float a0, float a1, uint16_t col) {
  if (a1 <= 360) {
    s.fillArc(cx, cy, r0, r1, a0, a1, col);
  } else {
    s.fillArc(cx, cy, r0, r1, a0, 360, col);
    s.fillArc(cx, cy, r0, r1, 0, a1 - 360, col);
  }
}

// Cut text to fit a width (measured with the sprite's current font), adding "..." when shortened
String fit(LGFX_Sprite& sp, const String& t, int maxW) {
  if (sp.textWidth(t.c_str()) <= maxW) return t;
  String r = t;
  while (r.length() > 1 && sp.textWidth((r + "...").c_str()) > maxW) r.remove(r.length() - 1);
  return r + "...";
}

void forgetDrawn() {
  lastHead = lastCpu = lastRam = lastStat = lastTitle = lastArtist = "";
  for (int i = 0; i < 5; i++) lastRow[i] = "";
}

// ---------------------------------------------------------------- screens

void drawFrame() {
  forgetDrawn();
  tft.fillScreen(TFT_BLACK);
  tft.drawFastHLine(0, 38, 480, C_LINE);
  tft.drawFastHLine(0, 206, 480, C_LINE);
  tft.drawFastVLine(318, 44, 156, C_LINE);
  tft.setTextDatum(top_left);
  tft.setTextColor(C_CYAN);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.drawString("NETWORK", 330, 46);
  tft.drawString("NOW PLAYING", 12, 214);
}

void drawGauge(int x, int y, const char* label, const String& v, const String& sub) {
  gauge.fillSprite(TFT_BLACK);
  const int cx = 77, cy = 74;
  arc(gauge, cx, cy, 62, 50, 135, 405, C_TRACK);
  if (v.length()) {
    int p = constrain(v.toInt(), 0, 100);
    if (p > 0) arc(gauge, cx, cy, 62, 50, 135, 135 + 270.0f * p / 100.0f, levelColour(p));
  }
  gauge.setTextDatum(middle_center);
  gauge.setTextColor(TFT_WHITE);
  gauge.setFont(&fonts::FreeSansBold18pt7b);
  String big = v.length() ? String(v + "%") : String("--");
  gauge.drawString(big.c_str(), cx, cy - 4);
  gauge.setFont(&fonts::FreeSansBold9pt7b);
  gauge.setTextColor(C_CYAN);
  gauge.drawString(label, cx, cy + 26);
  gauge.setFont(&fonts::FreeSans9pt7b);
  gauge.setTextColor(C_LABEL);
  gauge.drawString(sub.c_str(), cx, 146);
  gauge.pushSprite(x, y);
}

// One label + value row in the right column, drawn off-screen then pushed in one go
void row(int i, int y, const char* label, const String& value, uint16_t col) {
  String shown = value.length() ? value : String("n/a");
  String key = shown + "#" + String(col);
  if (key == lastRow[i]) return;
  lastRow[i] = key;
  rowS.fillSprite(TFT_BLACK);
  rowS.setFont(&fonts::FreeSans9pt7b);
  rowS.setTextDatum(middle_left);
  rowS.setTextColor(C_LABEL);
  rowS.drawString(label, 8, 12);
  rowS.setFont(&fonts::FreeSansBold9pt7b);
  rowS.setTextDatum(middle_right);
  rowS.setTextColor(col);
  rowS.drawString(shown.c_str(), 150, 12);
  rowS.pushSprite(322, y);
}

void drawData(const String& s) {
  // Header (changes once a minute)
  String head = val(s, "host") + "|" + val(s, "time");
  if (head != lastHead) {
    lastHead = head;
    lineS.fillSprite(TFT_BLACK);
    lineS.setFont(&fonts::FreeSansBold12pt7b);
    lineS.setTextDatum(middle_left);
    lineS.setTextColor(C_CYAN);
    lineS.drawString(val(s, "host").c_str(), 12, 19);
    lineS.setTextDatum(middle_right);
    lineS.setTextColor(TFT_WHITE);
    lineS.drawString(val(s, "time").c_str(), 468, 19);
    lineS.pushSprite(0, 0);
  }

  // Gauges (only when the number changes)
  String cpu = val(s, "cpu");
  if (cpu != lastCpu) { lastCpu = cpu; drawGauge(2, 44, "CPU", cpu, ""); }
  String ram = val(s, "ram"), ramu = val(s, "ramu"), ramt = val(s, "ramt");
  String ramKey = ram + "|" + ramu;
  if (ramKey != lastRam) {
    lastRam = ramKey;
    drawGauge(160, 44, "RAM", ram, ramu.length() ? String(ramu + " / " + ramt + " GB") : String(""));
  }

  // Right column
  String dn = val(s, "dn"), up = val(s, "up"), inet = val(s, "inet");
  row(0, 68, "Down", dn.length() ? String(dn + " Mbps") : String(""), TFT_WHITE);
  row(1, 92, "Up", up.length() ? String(up + " Mbps") : String(""), TFT_WHITE);
  row(2, 116, "Internet", inet.length() ? String(inet + " ms") : String("no reply"), inet.length() ? C_GREEN : C_AMBER);
  String disk = val(s, "disk");
  row(3, 140, "Disk C:", disk.length() ? String(disk + "%") : String(""), disk.length() ? levelColour(disk.toInt()) : (uint16_t)TFT_WHITE);
  String bat = val(s, "bat"), batst = val(s, "batst");
  if (bat.length()) {
    row(4, 164, "Battery", String(bat + "% " + (batst == "Charging" ? "+" : "")), bat.toInt() <= 20 ? C_RED : (uint16_t)TFT_WHITE);
  } else {
    String gpu = val(s, "gpu");
    row(4, 164, "GPU", gpu.length() ? String(gpu + "%") : String(""), TFT_WHITE);
  }

  // Now playing: state line, title, artist (each only when changed)
  String app = val(s, "mapp"), st = val(s, "ms"), title = val(s, "mt"), artist = val(s, "ma");
  String stat = st + "|" + app;
  if (stat != lastStat) {
    lastStat = stat;
    statS.fillSprite(TFT_BLACK);
    if (st.length()) {
      statS.setFont(&fonts::FreeSans9pt7b);
      statS.setTextDatum(middle_right);
      statS.setTextColor(st == "playing" ? C_GREEN : C_AMBER);
      String up2 = st; up2.toUpperCase();
      String headTxt = app.length() ? String(up2 + "  -  " + app) : up2;
      statS.drawString(headTxt.c_str(), 322, 10);
    }
    statS.pushSprite(146, 210);
  }
  if (title != lastTitle) {
    lastTitle = title;
    lineS.fillSprite(TFT_BLACK);
    lineS.setFont(&fonts::FreeSansBold12pt7b);
    lineS.setTextDatum(middle_left);
    lineS.setTextColor(title.length() ? (uint16_t)TFT_WHITE : C_DIM);
    String t = title.length() ? fit(lineS, title, 456) : String("Nothing playing");
    lineS.drawString(t.c_str(), 12, 18);
    lineS.pushSprite(0, 238);
  }
  if (artist != lastArtist) {
    lastArtist = artist;
    lineS.fillSprite(TFT_BLACK);
    lineS.setFont(&fonts::FreeSans12pt7b);
    lineS.setTextDatum(middle_left);
    lineS.setTextColor(C_SOFT);
    lineS.drawString(fit(lineS, artist, 456).c_str(), 12, 18);
    lineS.pushSprite(0, 276);
  }
}

// ---------------------------------------------------------------- time
bool timeValid() { return time(nullptr) > 1735689600; }   // after 1 Jan 2025

void setTimeFromLaptop(const String& ep) {
  long e = ep.toInt();
  if (e < 1735689600) return;
  long diff = e - (long)time(nullptr);
  if (diff > 2 || diff < -2) {
    struct timeval tv = {(time_t)e, 0};
    settimeofday(&tv, nullptr);
  }
}

bool wifiOn = false;
uint32_t wifiStartedAt = 0, wifiConnectedAt = 0, wifiNextTry = 0;

void wifiStart() {
  if (!strlen(WIFI_SSID)) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTzTime(TZ_POSIX, "pool.ntp.org", "time.google.com");
  wifiOn = true;
  wifiStartedAt = millis();
  wifiConnectedAt = 0;
  Serial.println("panel: wifi on (time only)");
}

void wifiStop() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  wifiOn = false;
  // try again in 10 minutes if we still have no time, otherwise in 12 hours
  wifiNextTry = millis() + (timeValid() ? 12UL * 3600 * 1000 : 10UL * 60 * 1000);
  Serial.println(timeValid() ? "panel: wifi off, time ok" : "panel: wifi off, no time yet");
}

void wifiTick(bool laptop) {
  if (!strlen(WIFI_SSID)) return;
  if (wifiOn) {
    if (WiFi.status() == WL_CONNECTED && !wifiConnectedAt) wifiConnectedAt = millis();
    bool synced = wifiConnectedAt && millis() - wifiConnectedAt > 15000 && timeValid();
    if (synced || millis() - wifiStartedAt > 60000) wifiStop();
  } else if (!laptop && (long)(millis() - wifiNextTry) >= 0) {
    wifiStart();
  }
}

// ---------------------------------------------------------------- namaz screen
uint16_t C_PAST, C_HILITE, C_NIGHT, C_DAY, C_SUN;
PrayerDay today, tomorrow;
long dayKey = -1;
int nzMinute = -1, nzNext = -2, nzSunX = -100;
int tlStart = 0, tlEnd = 1440;

const char* EV_NAME[6] = {"Fajr", "Sunrise", "Dhuhr", "Asr", "Maghrib", "Isha"};
const char* EV_SHORT[6] = {"Fajr", "Rise", "Dhuhr", "Asr", "Set", "Isha"};

int evMin(const PrayerDay& p, int i) {
  const int v[6] = {p.fajr, p.sunrise, p.dhuhr, p.asr, p.maghrib, p.isha};
  return v[i];
}

String hm(int m) {
  m = ((m % 1440) + 1440) % 1440;
  char b[8];
  snprintf(b, sizeof(b), "%02d:%02d", m / 60, m % 60);
  return String(b);
}

void computeDays(const tm& t) {
  long key = (t.tm_year + 1900) * 10000L + (t.tm_mon + 1) * 100 + t.tm_mday;
  if (key == dayKey) return;
  dayKey = key;
  today = prayerTimes(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, LAT, LNG, TZ_HOURS);
  time_t tt = time(nullptr) + 86400;
  tm t2;
  localtime_r(&tt, &t2);
  tomorrow = prayerTimes(t2.tm_year + 1900, t2.tm_mon + 1, t2.tm_mday, LAT, LNG, TZ_HOURS);
  tlStart = ((today.fajr - 30) / 60) * 60;
  tlEnd = ((today.isha + 30 + 59) / 60) * 60;
}

int tlX(int m) { return 12 + (long)(m - tlStart) * 456 / (tlEnd - tlStart); }

// Day timeline: night / daylight track plus a tick and label for each time
void drawTrack(int nextIdx) {
  int xr = tlX(today.sunrise), xs = tlX(today.maghrib);
  tft.fillRoundRect(12, 256, xr - 12, 4, 2, C_NIGHT);
  tft.fillRoundRect(xr, 256, xs - xr, 4, 2, C_DAY);
  tft.fillRoundRect(xs, 256, 468 - xs, 4, 2, C_NIGHT);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextDatum(middle_center);
  for (int i = 0; i < 6; i++) {
    int x = tlX(evMin(today, i));
    uint16_t c = (i == nextIdx) ? C_CYAN : C_DIM;
    tft.drawFastVLine(x, 249, 18, c);
    tft.setTextColor(c);
    tft.drawString(EV_SHORT[i], constrain(x, 20, 460), 278);
  }
}

void namazFrame() {
  tft.fillScreen(TFT_BLACK);
  tft.drawFastHLine(0, 38, 480, C_LINE);
  tft.drawFastVLine(232, 44, 184, C_LINE);
  tft.drawFastHLine(0, 236, 480, C_LINE);
  nzMinute = -1;
  nzNext = -2;
  nzSunX = -100;
}

void namazTick() {
  time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  if (t.tm_min == nzMinute) return;
  nzMinute = t.tm_min;
  computeDays(t);
  int nowMin = t.tm_hour * 60 + t.tm_min;

  int next = 6;   // 6 = tomorrow's Fajr
  for (int i = 0; i < 6; i++) if (evMin(today, i) > nowMin) { next = i; break; }
  int nextMin = next < 6 ? evMin(today, next) : tomorrow.fajr + 1440;
  int prevMin = next == 0 ? today.isha - 1440 : evMin(today, next == 6 ? 5 : next - 1);
  const char* nextName = EV_NAME[next < 6 ? next : 0];
  const char* prevName = EV_NAME[next == 0 ? 5 : (next == 6 ? 5 : next - 1)];
  int hl = next < 6 ? next : 0;   // highlighted row

  // Header
  lineS.fillSprite(TFT_BLACK);
  lineS.setFont(&fonts::FreeSansBold12pt7b);
  lineS.setTextDatum(middle_left);
  lineS.setTextColor(C_CYAN);
  lineS.drawString(CITY, 12, 19);
  char date[24];
  strftime(date, sizeof(date), "%a %d %b", &t);
  lineS.setFont(&fonts::FreeSans9pt7b);
  lineS.setTextDatum(middle_center);
  lineS.setTextColor(C_DIM);
  lineS.drawString(date, 240, 19);
  lineS.setFont(&fonts::FreeSansBold12pt7b);
  lineS.setTextDatum(middle_right);
  lineS.setTextColor(TFT_WHITE);
  lineS.drawString(hm(nowMin).c_str(), 468, 19);
  lineS.pushSprite(0, 0);

  // Next prayer name, time and the list: only when the next prayer changes
  if (next != nzNext) {
    nzNext = next;
    tft.fillRect(0, 40, 231, 120, TFT_BLACK);
    tft.setTextDatum(top_left);
    tft.setFont(&fonts::FreeSansBold9pt7b);
    tft.setTextColor(C_CYAN);
    tft.drawString(next == 1 ? "NEXT" : "NEXT PRAYER", 14, 48);
    tft.setFont(&fonts::FreeSansBold18pt7b);
    tft.setTextColor(TFT_WHITE);
    tft.drawString(nextName, 14, 68);
    tft.setFont(&fonts::FreeSansBold24pt7b);
    tft.drawString(hm(nextMin).c_str(), 14, 104);

    tft.fillRect(234, 40, 246, 195, TFT_BLACK);
    for (int i = 0; i < 6; i++) {
      int y = 44 + i * 31;
      bool isNext = (i == hl);
      bool past = !isNext && (next == 6 || i < next);
      if (isNext) {
        tft.fillRect(240, y, 236, 28, C_HILITE);
        tft.fillRect(240, y, 3, 28, C_CYAN);
      }
      tft.setFont(isNext ? &fonts::FreeSansBold12pt7b : &fonts::FreeSans12pt7b);
      tft.setTextColor(isNext ? (uint16_t)TFT_WHITE : (past ? C_PAST : C_LABEL));
      tft.setTextDatum(middle_left);
      tft.drawString(EV_NAME[i], 252, y + 14);
      tft.setTextDatum(middle_right);
      int m = (next == 6 && i == 0) ? tomorrow.fajr : evMin(today, i);
      tft.drawString(hm(m).c_str(), 468, y + 14);
    }

    tft.fillRect(0, 238, 480, 82, TFT_BLACK);
    drawTrack(next < 6 ? next : -1);
    int day = today.maghrib - today.sunrise;
    String foot = "Sunrise " + hm(today.sunrise) + "    Sunset " + hm(today.maghrib) +
                  "    Daylight " + String(day / 60) + "h " + (day % 60 < 10 ? "0" : "") + String(day % 60) + "m";
    tft.setFont(&fonts::FreeSans9pt7b);
    tft.setTextDatum(middle_center);
    tft.setTextColor(C_DIM);
    tft.drawString(foot.c_str(), 240, 304);
    nzSunX = -100;
  }

  // Countdown, progress bar and caption (every minute)
  int left = nextMin - nowMin;
  char cd[24];
  if (left < 60) snprintf(cd, sizeof(cd), "in %d min", left);
  else snprintf(cd, sizeof(cd), "in %d h %02d min", left / 60, left % 60);
  tft.fillRect(10, 156, 220, 30, TFT_BLACK);
  tft.setTextDatum(top_left);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.setTextColor(C_GREEN);
  tft.drawString(cd, 14, 158);
  int span = nextMin - prevMin;
  int done = span > 0 ? constrain((long)(nowMin - prevMin) * 200 / span, 0, 200) : 0;
  tft.fillRect(14, 192, 200, 8, C_TRACK);
  tft.fillRect(14, 192, done, 8, C_GREEN);
  tft.fillRect(10, 204, 220, 24, TFT_BLACK);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextColor(C_DIM);
  String cap = String(prevName) + " " + hm(prevMin) + " to " + nextName + " " + hm(nextMin);
  tft.drawString(cap.c_str(), 14, 208);

  // Sun on the timeline: move only the dot, redrawing the small strip it leaves
  int sx = (nowMin >= tlStart && nowMin <= tlEnd) ? tlX(nowMin) : -100;
  if (sx != nzSunX) {
    if (nzSunX > -100) {
      tft.setClipRect(nzSunX - 10, 246, 20, 24);
      tft.fillRect(nzSunX - 10, 246, 20, 24, TFT_BLACK);
      drawTrack(next < 6 ? next : -1);
      tft.clearClipRect();
    }
    if (sx > -100) {
      tft.fillCircle(sx, 258, 7, C_SUN);
      tft.drawCircle(sx, 258, 8, TFT_BLACK);
    }
    nzSunX = sx;
  }
}

void drawNoTime() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(middle_center);
  tft.setTextColor(C_CYAN);
  tft.setFont(&fonts::FreeSansBold18pt7b);
  tft.drawString("Waiting for the time", 240, 120);
  tft.setTextColor(TFT_WHITE);
  tft.setFont(&fonts::FreeSans12pt7b);
  tft.drawString("Start run.bat on the laptop,", 240, 170);
  tft.drawString(strlen(WIFI_SSID) ? "or turn on the phone hotspot." : "or set up Wi-Fi (secrets.h).", 240, 200);
  tft.setTextColor(C_DIM);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.drawString("Without a clock battery the board can't know today's date by itself.", 240, 245);
}

// ---------------------------------------------------------------- pictures
int photoIndex = -1;

void drawPhoto() {
#if PHOTO_COUNT > 0
  photoIndex = (photoIndex + 1) % PHOTO_COUNT;   // next picture each time
  // Straight to the screen: a full-screen sprite (300 KB) doesn't fit without PSRAM.
  if (!tft.drawJpg(PHOTOS[photoIndex].data, PHOTOS[photoIndex].len, 0, 0)) {
    tft.fillScreen(TFT_BLACK);
    Serial.printf("panel: picture %d could not be read\n", photoIndex + 1);
  }
#endif
}

// ---------------------------------------------------------------- setup / loop
Mode mode = M_NONE;
uint32_t modeSince = 0;

// ---------------------------------------------------------------- touch pads
bool padDown[3] = {false, false, false};
bool padHeld[3] = {false, false, false};
uint32_t padSince[3] = {0, 0, 0};
bool skipNow = false;      // pad 1 tap: go to the next screen now
bool frozen = false;       // pad 1 hold: stay on this screen
bool screenOff = false;    // (screen off: not on a pad at the moment)
uint32_t padRepeat = 0;    // pad 3 hold: next "volume down" step
uint32_t toastUntil = 0;   // a short message is on screen until then

void padsBegin() {
  for (int i = 0; i < 3; i++) {
    pinMode(PAD_PWR[i], OUTPUT);
    digitalWrite(PAD_PWR[i], HIGH);
    pinMode(PAD_IO[i], INPUT_PULLDOWN);   // a pad that isn't wired yet just reads "not touched"
  }
}

void toast(const char* msg) {
  tft.fillRoundRect(140, 270, 200, 40, 8, C_HILITE);
  tft.setTextDatum(middle_center);
  tft.setTextColor(TFT_WHITE);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.drawString(msg, 240, 290);
  toastUntil = millis() + 1500;
}

void padTap(int i) {
  if (i == 0) {
    skipNow = true;
  } else if (i == 1) {
    Serial.print("B|media=play_pause\n");   // run.bat's app presses play/pause on the laptop
  } else {
    Serial.print("B|media=vol_up\n");
  }
}

void padHold(int i) {
  if (i == 0) {
    frozen = !frozen;
    if (!screenOff) toast(frozen ? "Screen held" : "Rotating");
  } else if (i == 1) {
    Serial.print("B|media=next\n");
  } else {
    Serial.print("B|media=vol_down\n");   // keeps going down while held (see padsTick)
    padRepeat = millis() + 300;
  }
}

void padsTick() {
  uint32_t now = millis();
  for (int i = 0; i < 3; i++) {
    bool on = digitalRead(PAD_IO[i]) == HIGH;
    if (on && !padDown[i]) {
      padDown[i] = true;
      padHeld[i] = false;
      padSince[i] = now;
    } else if (on && !padHeld[i] && now - padSince[i] >= HOLD_MS) {
      padHeld[i] = true;
      padHold(i);                           // fires while still touching, so you feel it happen
    } else if (on && padHeld[i] && i == 2 && now >= padRepeat) {
      Serial.print("B|media=vol_down\n");  // pad 3 held: one step down every 0.3 s
      padRepeat = now + 300;
    } else if (!on && padDown[i]) {
      padDown[i] = false;
      if (!padHeld[i] && now - padSince[i] >= 30) padTap(i);   // ignore blips under 30 ms
    }
  }
}

// The screens to cycle through right now, in order.
int buildCycle(bool laptop, Mode* list) {
  int n = 0;
  if (laptop) list[n++] = M_STATUS;
  if (timeValid()) list[n++] = M_NAMAZ;
  else if (!laptop) list[n++] = M_NOTIME;
  if (PHOTO_COUNT > 0) list[n++] = M_PHOTO;
  return n;
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("panel: starting");
  tft.init();
  tft.setRotation(1);   // landscape 480 x 320
  Serial.println("panel: screen started");

  C_DIM = tft.color565(185, 195, 210);    // secondary text (brighter: this screen shows greys faint)
  C_LABEL = tft.color565(215, 220, 228);  // row labels: Down, Up, Internet...
  C_SOFT = tft.color565(170, 200, 235);   // artist name
  C_TRACK = tft.color565(45, 55, 80);
  C_LINE = tft.color565(40, 48, 70);
  C_CYAN = tft.color565(34, 211, 238);
  C_GREEN = tft.color565(52, 211, 153);
  C_AMBER = tft.color565(251, 191, 36);
  C_RED = tft.color565(248, 113, 113);
  C_PAST = tft.color565(110, 119, 135);
  C_HILITE = tft.color565(12, 58, 72);
  C_NIGHT = tft.color565(43, 58, 107);
  C_DAY = tft.color565(242, 179, 61);
  C_SUN = tft.color565(255, 210, 90);

  setenv("TZ", TZ_POSIX, 1);
  tzset();

  gauge.setColorDepth(16);
  lineS.setColorDepth(16);
  rowS.setColorDepth(16);
  statS.setColorDepth(16);
  bool ok = gauge.createSprite(156, 156) && lineS.createSprite(480, 36) &&
            rowS.createSprite(156, 24) && statS.createSprite(330, 20);
  Serial.printf("panel: sprites %s\n", ok ? "ok" : "FAILED (not enough memory)");
  padsBegin();
  wifiStart();   // only if Wi-Fi is set up in secrets.h
}

void loop() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') {
      if (rxLine.startsWith("S|")) {
        latest = rxLine;
        haveNew = true;
      }
      rxLine = "";
    } else if (c != '\r' && rxLine.length() < 600) {
      rxLine += c;
    }
  }

  bool fresh = haveNew;
  if (haveNew) {
    haveNew = false;
    lastData = millis();
    waiting = false;
    setTimeFromLaptop(val(latest, "epoch"));
  }
  if (!waiting && millis() - lastData > 4000) waiting = true;
  bool laptop = !waiting;
  wifiTick(laptop);
  padsTick();

  if (screenOff) {                // pad 3: screen stays black until tapped again
    delay(10);
    return;
  }

  // Which screen? Laptop: stats -> namaz -> picture. USB power only: namaz -> picture.
  Mode cycle[4];
  int n = buildCycle(laptop, cycle);
  int at = -1;
  for (int i = 0; i < n; i++) if (cycle[i] == mode) at = i;
  Mode want;
  if (at < 0) want = cycle[0];                                   // first start, or laptop came/went
  else if (n > 1 && (skipNow || (!frozen && millis() - modeSince >= SWITCH_MS))) want = cycle[(at + 1) % n];
  else if (skipNow && mode == M_PHOTO) { drawPhoto(); modeSince = millis(); want = mode; }   // only pictures: next one
  else want = mode;
  skipNow = false;

  // A message from pad 1 hold: put the screen back after it has been seen.
  if (toastUntil && millis() > toastUntil) {
    toastUntil = 0;
    if (want == mode) mode = M_NONE;   // forces a full redraw below
  }

  if (want != mode) {
    mode = want;
    modeSince = millis();
    if (mode == M_STATUS) {
      drawFrame();
      if (latest.length()) drawData(latest);
    } else if (mode == M_NAMAZ) {
      namazFrame();
    } else if (mode == M_PHOTO) {
      drawPhoto();
    } else {
      drawNoTime();
    }
  } else if (mode == M_STATUS && fresh) {
    drawData(latest);
  }
  if (mode == M_NAMAZ) namazTick();
  delay(10);
}
