// System Status panel - live data from the laptop over USB, namaz times, clock, weather, pictures
//
// Screens, every 10 s: [alert] -> [stats] -> namaz -> clock -> [ayah] -> [hadith] -> [weather] -> [dollar] -> [GIF] -> [pictures]
//   alert: only while something is wrong on the laptop (CPU/RAM high, disk full, battery low, no internet)
//   stats: only while the laptop is connected (run.bat running)
//   weather: only when fresh weather is known (from run.bat, or over the hotspot)
//   ayah / hadith: one card of each per day, if there are cards in the board's storage
//   dollar: mid-market USD rate and the POC rate (x 0.97), if RATE_API_KEY is in secrets.h
//   GIFs and pictures: from the board's storage
// Pictures, Ayah and Hadith cards and GIFs come from the laptop's panel\content folders: run.bat
// copies them over the USB cable into the board's storage (see "storage" below). No Arduino upload.
// Touch pads: 1 next screen / hold screen, 2 play-pause / next track, 3 volume up / down.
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

#include <LittleFS.h>   // before LovyanGFX, so tft.drawJpgFile() can read from the board's storage
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include <time.h>
#include <sys/time.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include "prayer.h"
#include "hijri.h"

// Optional Wi-Fi (only used to fetch the time). Copy secrets.example.h to secrets.h and fill it in.
// secrets.h is ignored by git, so the password never goes to GitHub.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef RATE_API_KEY
#define RATE_API_KEY ""   // ExchangeRate-API key for the dollar screen (in secrets.h)
#endif
#ifndef WIFI_SSID
#define WIFI_SSID ""
#define WIFI_PASS ""
#endif

// GIF screen: needs the AnimatedGIF library (Library Manager, by Larry Bank).
// (Included directly: Arduino only finds a library when it sees a plain #include of it.)
#include <AnimatedGIF.h>
#define HAVE_GIF 1
#include <WiFiClientSecure.h>

// ---------------------------------------------------------------- settings
static const char* CITY = "LAHORE";
static const double LAT = 31.5204, LNG = 74.3587, TZ_HOURS = 5;   // Lahore, Pakistan Standard Time
static const char* TZ_POSIX = "PKT-5";
static const uint32_t SWITCH_MS = 10000;                           // next screen every 10 s
static const int HIJRI_ADJ = -1;      // -1 = one day after Saudi (usual in Pakistan), 0 = same as Saudi
static const bool CLOCK_24H = false;  // big clock: false = 3:45 PM, true = 15:45

// Alerts (only while the laptop is connected)
static const int ALERT_CPU = 90, ALERT_RAM = 90, ALERT_DISK = 95, ALERT_BAT = 20;   // percent
static const uint32_t ALERT_HOLD_MS = 30000;   // CPU / RAM must stay high this long
static const uint32_t NET_DOWN_MS = 20000;     // internet must be down this long

// Built-in RGB LED (the square chip marked RGB). On some YD boards the "RGB" solder bridge on the
// back must be closed for it to work.
static const int LED_PIN = 48;
static const int LED_MAX = 50;                 // brightness 0-255; 50 is about 20%
static const int LED_PRE_MIN = 10;             // green breathe this many minutes before a namaz
static const int LED_GLOW_MIN = 5;             // white glow this many minutes from namaz time

// Declared up here: Arduino adds function prototypes near the top of the sketch,
// and buildCycle(..., Mode*) needs Mode to exist by then.
enum Mode { M_NONE, M_STATUS, M_NAMAZ, M_NOTIME, M_PHOTO, M_CLOCK, M_WEATHER, M_ALERT, M_AYAH, M_HADITH, M_USD, M_GIF };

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

// ---------------------------------------------------------------- weather data
// From the laptop (run.bat fetches it) or, without the laptop, over the hotspot.
// Source: Open-Meteo (free, no account or key).
struct Weather {
  bool ok = false;
  float t = 0, feels = 0, wind = 0;
  int hum = 0, code = 0, rain = -1;
  int dMax[3] = {0, 0, 0}, dMin[3] = {0, 0, 0}, dCode[3] = {0, 0, 0};
  time_t at = 0;   // when it was fetched
};
Weather wx;

bool weatherFresh() { return wx.ok && timeValid() && time(nullptr) - wx.at < 3 * 3600; }

// Laptop format: "t,feels,hum,wind,code,rain;max,min,code;max,min,code;max,min,code"
void weatherFromLaptop(const String& w, const String& at) {
  if (!w.length()) return;
  time_t a = (time_t)at.toInt();
  if (a == wx.at) return;   // nothing new
  Weather n;
  int part = 0, start = 0;
  for (int i = 0; i <= (int)w.length(); i++) {
    if (i == (int)w.length() || w[i] == ';') {
      String seg = w.substring(start, i);
      float v[6] = {0, 0, 0, 0, 0, 0};
      int k = 0, s2 = 0;
      for (int j = 0; j <= (int)seg.length() && k < 6; j++) {
        if (j == (int)seg.length() || seg[j] == ',') {
          v[k++] = seg.substring(s2, j).toFloat();
          s2 = j + 1;
        }
      }
      if (part == 0) {
        if (k < 6) return;
        n.t = v[0]; n.feels = v[1]; n.hum = (int)v[2]; n.wind = v[3]; n.code = (int)v[4]; n.rain = (int)v[5];
      } else if (part <= 3 && k >= 3) {
        n.dMax[part - 1] = lround(v[0]); n.dMin[part - 1] = lround(v[1]); n.dCode[part - 1] = (int)v[2];
      }
      part++;
      start = i + 1;
    }
  }
  n.ok = part >= 4;
  n.at = a;
  if (n.ok) wx = n;
}

float jsonNum(const String& j, int from, const char* key, bool& ok) {
  String k = String("\"") + key + "\":";
  int i = j.indexOf(k, from);
  if (i < 0) { ok = false; return 0; }
  i += k.length();
  if (j.startsWith("null", i)) { ok = false; return 0; }
  return j.substring(i, i + 12).toFloat();
}

int jsonArr(const String& j, int from, const char* key, float* out, int n) {
  String k = String("\"") + key + "\":[";
  int i = j.indexOf(k, from);
  if (i < 0) return 0;
  i += k.length();
  int c = 0;
  while (c < n) {
    out[c++] = j.startsWith("null", i) ? -1 : j.substring(i, i + 12).toFloat();
    int comma = j.indexOf(',', i), close = j.indexOf(']', i);
    if (close < 0 || comma < 0 || comma > close) break;
    i = comma + 1;
  }
  return c;
}

bool weatherFetchBoard() {
  char url[320];
  snprintf(url, sizeof(url),
           "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code"
           "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
           "&timezone=auto&forecast_days=3",
           LAT, LNG);
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(url)) return false;
  int code = http.GET();
  if (code != 200) {
    http.end();
    Serial.printf("panel: weather failed (%d)\n", code);
    return false;
  }
  String j = http.getString();
  http.end();
  int c = j.indexOf("\"current\":{"), d = j.indexOf("\"daily\":{");
  if (c < 0 || d < 0) return false;
  bool ok = true;
  Weather n;
  n.t = jsonNum(j, c, "temperature_2m", ok);
  n.feels = jsonNum(j, c, "apparent_temperature", ok);
  n.hum = (int)jsonNum(j, c, "relative_humidity_2m", ok);
  n.wind = jsonNum(j, c, "wind_speed_10m", ok);
  n.code = (int)jsonNum(j, c, "weather_code", ok);
  float mx[3], mn[3], wc[3], rp[3];
  if (jsonArr(j, d, "temperature_2m_max", mx, 3) < 3 || jsonArr(j, d, "temperature_2m_min", mn, 3) < 3 ||
      jsonArr(j, d, "weather_code", wc, 3) < 3) return false;
  n.rain = jsonArr(j, d, "precipitation_probability_max", rp, 3) > 0 ? (int)rp[0] : -1;
  for (int i = 0; i < 3; i++) {
    n.dMax[i] = lround(mx[i]); n.dMin[i] = lround(mn[i]); n.dCode[i] = (int)wc[i];
  }
  if (!ok) return false;
  n.ok = true;
  n.at = time(nullptr);
  wx = n;
  Serial.println("panel: weather updated");
  return true;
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
  Serial.println("panel: wifi starting (low power)");
  Serial.flush();
  // Low transmit power: full power pulls a current spike that dropped the voltage on USB power
  // ("Brownout detector was triggered" and a restart loop). The hotspot is close, so this is plenty.
  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  configTzTime(TZ_POSIX, "pool.ntp.org", "time.google.com");
  wifiOn = true;
  wifiStartedAt = millis();
  wifiConnectedAt = 0;
  Serial.println("panel: wifi on (time and weather)");
}

void wifiStop() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  wifiOn = false;
  // again in 10 minutes if we still have no time, otherwise in 30 minutes for fresh weather
  wifiNextTry = millis() + (timeValid() ? 30UL * 60 * 1000 : 10UL * 60 * 1000);
  Serial.println(timeValid() ? "panel: wifi off, time ok" : "panel: wifi off, no time yet");
}

void wifiTick(bool laptop) {
  if (!strlen(WIFI_SSID)) return;
  if (wifiOn) {
    if (WiFi.status() == WL_CONNECTED && !wifiConnectedAt) wifiConnectedAt = millis();
    bool synced = wifiConnectedAt && millis() - wifiConnectedAt > 15000 && timeValid();
    if (synced) {
      weatherFetchBoard();   // takes a second or two
      usdFetchBoardIfDue();
    }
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

// ---- Hijri date and the Ramzan / Eid countdown (shown on the namaz and clock screens)
bool hijriOf(const tm& t, int& y, int& m, int& d) {
  return hijriFromDay(civilDay(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday), HIJRI_ADJ, y, m, d);
}

String hijriText(const tm& t) {
  int y, m, d;
  if (!hijriOf(t, y, m, d)) return "";
  return String(d) + " " + HIJRI_MONTH[m - 1] + " " + String(y);
}

String eventText(const tm& t) {
  int y, m, d;
  if (!hijriOf(t, y, m, d)) return "";
  long today = civilDay(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
  char b[48];
  long n;
  if (m < 9 || (m == 12 && d > 13)) {
    int ry = m < 9 ? y : y + 1;
    long st = hijriMonthStart(ry, 9, HIJRI_ADJ);
    if (st < 0) return "";
    n = st - today;
    if (n == 1) return "Ramzan from tomorrow (moon sighting)";
    snprintf(b, sizeof(b), "Ramzan in ~%ld days", n);
  } else if (m == 9) {
    long st = hijriMonthStart(y, 10, HIJRI_ADJ);
    if (st < 0) return "";
    snprintf(b, sizeof(b), "Ramzan day %d   Eid in ~%ld days", d, st - today);
  } else if (m == 10 && d <= 3) {
    return "Eid ul-Fitr Mubarak";
  } else if (m < 12 || d < 10) {
    long st = hijriMonthStart(y, 12, HIJRI_ADJ);
    if (st < 0) return "";
    n = st + 9 - today;
    if (n == 1) return "Eid ul-Adha tomorrow";
    snprintf(b, sizeof(b), "Eid ul-Adha in ~%ld days", n);
  } else {
    return "Eid ul-Adha Mubarak";
  }
  return String(b);
}

// Next prayer from now: index 0..5 in today, 6 = tomorrow's Fajr. Minutes after today's midnight.
int nextPrayer(int nowMin, int& nextMin) {
  for (int i = 0; i < 6; i++) {
    if (i == 1) continue;   // sunrise is not a prayer
    if (evMin(today, i) > nowMin) { nextMin = evMin(today, i); return i; }
  }
  nextMin = tomorrow.fajr + 1440;
  return 6;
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
    tft.setFont(&fonts::FreeSans9pt7b);
    tft.setTextDatum(middle_left);
    tft.setTextColor(C_SOFT);
    tft.drawString(hijriText(t).c_str(), 12, 304);
    tft.setTextDatum(middle_right);
    tft.setTextColor(C_AMBER);
    tft.drawString(eventText(t).c_str(), 468, 304);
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

// ---------------------------------------------------------------- big clock screen
int clkMin = -1, clkSec = -1;

void clockFrame() {
  tft.fillScreen(TFT_BLACK);
  clkMin = -1;
  clkSec = -1;
}

void clockTick() {
  time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  if (t.tm_sec == clkSec) return;
  clkSec = t.tm_sec;

  if (t.tm_min != clkMin) {
    clkMin = t.tm_min;
    computeDays(t);
    int h = t.tm_hour;
    const char* ampm = "";
    if (!CLOCK_24H) {
      ampm = h < 12 ? "AM" : "PM";
      h = h % 12;
      if (h == 0) h = 12;
    }
    char hhmm[8];
    snprintf(hhmm, sizeof(hhmm), CLOCK_24H ? "%02d:%02d" : "%d:%02d", h, t.tm_min);

    tft.fillRect(0, 10, 480, 270, TFT_BLACK);
    tft.setFont(&fonts::Font7);          // seven-segment digits
    tft.setTextSize(2.2);
    tft.setTextColor(TFT_WHITE);
    int w = tft.textWidth(hhmm);
    int ampmW = CLOCK_24H ? 0 : 50;
    int x = (480 - w - ampmW) / 2;
    tft.setTextDatum(top_left);
    tft.drawString(hhmm, x, 24);
    tft.setTextSize(1);
    if (!CLOCK_24H) {
      tft.setFont(&fonts::FreeSansBold12pt7b);
      tft.setTextColor(C_CYAN);
      tft.drawString(ampm, x + w + 10, 104);
    }

    char date[40];
    strftime(date, sizeof(date), "%A, %d %B %Y", &t);
    tft.setTextDatum(middle_center);
    tft.setFont(&fonts::FreeSansBold12pt7b);
    tft.setTextColor(C_LABEL);
    tft.drawString(date, 240, 170);
    tft.setFont(&fonts::FreeSans12pt7b);
    tft.setTextColor(C_SOFT);
    tft.drawString(hijriText(t).c_str(), 240, 202);

    int nowMin = t.tm_hour * 60 + t.tm_min, nextMin;
    int nx = nextPrayer(nowMin, nextMin);
    int left = nextMin - nowMin;
    char np[48];
    if (left < 60) snprintf(np, sizeof(np), "%s %s   in %d min", EV_NAME[nx < 6 ? nx : 0], hm(nextMin).c_str(), left);
    else snprintf(np, sizeof(np), "%s %s   in %d h %02d min", EV_NAME[nx < 6 ? nx : 0], hm(nextMin).c_str(), left / 60, left % 60);
    tft.setFont(&fonts::FreeSansBold12pt7b);
    tft.setTextColor(C_GREEN);
    tft.drawString(np, 240, 240);
    tft.fillRect(40, 296, 400, 6, C_TRACK);
  }
  // seconds bar
  int sw = (clkSec + 1) * 400 / 60;
  tft.fillRect(40, 296, sw, 6, C_CYAN);
  if (sw < 400) tft.fillRect(40 + sw, 296, 400 - sw, 6, C_TRACK);
}

// ---------------------------------------------------------------- weather screen
time_t wxDrawn = 0;

const char* wxText(int c) {
  if (c == 0) return "Clear sky";
  if (c == 1) return "Mostly clear";
  if (c == 2) return "Partly cloudy";
  if (c == 3) return "Cloudy";
  if (c == 45 || c == 48) return "Fog";
  if (c >= 51 && c <= 57) return "Drizzle";
  if (c >= 61 && c <= 67) return "Rain";
  if (c >= 71 && c <= 77) return "Snow";
  if (c >= 80 && c <= 82) return "Showers";
  if (c == 85 || c == 86) return "Snow showers";
  if (c >= 95) return "Thunderstorm";
  return "Weather";
}

// Simple drawn icon, centre (x, y), size r (about the sun's radius)
void wxIcon(int x, int y, int r, int c) {
  uint16_t cloud = tft.color565(205, 214, 228), grey = tft.color565(150, 160, 175);
  bool sun = c <= 2, clouds = c >= 1, fog = c == 45 || c == 48;
  if (fog) {
    for (int i = 0; i < 4; i++) tft.fillRoundRect(x - r - 4, y - r + i * (r / 2 + 2), 2 * r + 8, r / 4 + 1, 2, grey);
    return;
  }
  if (sun) {
    int sx = clouds ? x - r / 2 : x, sy = clouds ? y - r / 2 : y, sr = clouds ? r * 2 / 3 : r * 3 / 4;
    for (int a = 0; a < 360; a += 45) {
      float rad = a * 0.0174533f;
      tft.drawLine(sx + cos(rad) * (sr + 3), sy + sin(rad) * (sr + 3), sx + cos(rad) * (sr + r / 3 + 3),
                   sy + sin(rad) * (sr + r / 3 + 3), C_SUN);
    }
    tft.fillCircle(sx, sy, sr, C_SUN);
  }
  if (clouds) {
    uint16_t cc = c >= 51 ? grey : cloud;
    tft.fillCircle(x - r / 2, y + r / 5, r / 2, cc);
    tft.fillCircle(x + r / 6, y - r / 6, r * 2 / 3, cc);
    tft.fillCircle(x + r * 3 / 4, y + r / 5, r / 2, cc);
    tft.fillRoundRect(x - r, y + r / 5, 2 * r + r / 4, r / 2, r / 4, cc);
  }
  int by = y + r * 3 / 4 + 4;
  if ((c >= 51 && c <= 67) || (c >= 80 && c <= 82)) {
    for (int i = -1; i <= 1; i++) tft.drawLine(x + i * r / 2, by, x + i * r / 2 - 4, by + r / 2, C_CYAN);
  } else if ((c >= 71 && c <= 77) || c == 85 || c == 86) {
    for (int i = -1; i <= 1; i++) tft.fillCircle(x + i * r / 2, by + r / 4, 2, TFT_WHITE);
  } else if (c >= 95) {
    tft.fillTriangle(x, by, x - r / 4, by + r / 3, x + r / 8, by + r / 3, C_AMBER);
    tft.fillTriangle(x - r / 8, by + r / 3, x + r / 4, by + r / 3, x - r / 8, by + r * 2 / 3, C_AMBER);
  }
}

void degreeAfter(int xRight, int yTop, int rad, uint16_t col) {
  tft.drawCircle(xRight + rad + 3, yTop + rad + 2, rad, col);
  tft.drawCircle(xRight + rad + 3, yTop + rad + 2, rad - 1, col);
}

void weatherDraw() {
  wxDrawn = wx.at;
  tft.fillScreen(TFT_BLACK);
  tft.drawFastHLine(0, 38, 480, C_LINE);
  tft.drawFastHLine(0, 236, 480, C_LINE);
  tft.drawFastVLine(240, 44, 184, C_LINE);

  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.setTextDatum(middle_left);
  tft.setTextColor(C_CYAN);
  tft.drawString("WEATHER", 12, 19);
  tft.setTextDatum(middle_center);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextColor(C_DIM);
  tft.drawString(CITY, 240, 19);
  tm at;
  localtime_r(&wx.at, &at);
  char upd[24];
  strftime(upd, sizeof(upd), "updated %H:%M", &at);
  tft.setTextDatum(middle_right);
  tft.drawString(upd, 468, 19);

  // Now: icon, big temperature, condition
  wxIcon(62, 100, 30, wx.code);
  char tbuf[8];
  snprintf(tbuf, sizeof(tbuf), "%d", (int)lround(wx.t));
  tft.setFont(&fonts::FreeSansBold24pt7b);
  tft.setTextSize(1.4);
  tft.setTextDatum(top_left);
  tft.setTextColor(TFT_WHITE);
  tft.drawString(tbuf, 112, 60);
  degreeAfter(112 + tft.textWidth(tbuf), 64, 6, TFT_WHITE);
  tft.setTextSize(1);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.setTextColor(C_LABEL);
  tft.drawString(wxText(wx.code), 14, 160);
  char fl[24];
  snprintf(fl, sizeof(fl), "Feels like %d", (int)lround(wx.feels));
  tft.setFont(&fonts::FreeSans12pt7b);
  tft.setTextColor(C_DIM);
  tft.drawString(fl, 14, 194);
  degreeAfter(14 + tft.textWidth(fl), 196, 3, C_DIM);

  // Details
  const char* lab[4] = {"Humidity", "Wind", "Rain today", "Today"};
  char v[4][24];
  snprintf(v[0], 24, "%d%%", wx.hum);
  snprintf(v[1], 24, "%d km/h", (int)lround(wx.wind));
  if (wx.rain >= 0) snprintf(v[2], 24, "%d%%", wx.rain);
  else snprintf(v[2], 24, "-");
  snprintf(v[3], 24, "%d / %d", wx.dMax[0], wx.dMin[0]);
  for (int i = 0; i < 4; i++) {
    int y = 64 + i * 42;
    tft.setFont(&fonts::FreeSans12pt7b);
    tft.setTextDatum(middle_left);
    tft.setTextColor(C_LABEL);
    tft.drawString(lab[i], 254, y);
    tft.setFont(&fonts::FreeSansBold12pt7b);
    tft.setTextDatum(middle_right);
    tft.setTextColor(i == 2 && wx.rain >= 50 ? C_CYAN : (uint16_t)TFT_WHITE);
    tft.drawString(v[i], 466, y);
  }

  // Three days
  const char* DAYS[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  time_t nowT = time(nullptr);
  for (int i = 0; i < 3; i++) {
    int cx = 80 + i * 160;
    time_t dt = nowT + i * 86400;
    tm td;
    localtime_r(&dt, &td);
    tft.setFont(&fonts::FreeSansBold9pt7b);
    tft.setTextDatum(middle_center);
    tft.setTextColor(i == 0 ? C_CYAN : C_LABEL);
    tft.drawString(i == 0 ? "Today" : DAYS[td.tm_wday], cx - 30, 256);
    wxIcon(cx - 30, 288, 13, wx.dCode[i]);
    char mm[16];
    snprintf(mm, sizeof(mm), "%d / %d", wx.dMax[i], wx.dMin[i]);
    tft.setFont(&fonts::FreeSans12pt7b);
    tft.setTextDatum(middle_left);
    tft.setTextColor(TFT_WHITE);
    tft.drawString(mm, cx + 2, 276);
  }
}

// ---------------------------------------------------------------- alerts
enum { AL_CPU = 1, AL_RAM = 2, AL_DISK = 4, AL_BAT = 8, AL_NET = 16 };
uint8_t alertMask = 0, alertSeen = 0, alertDrawn = 0;
bool alertJump = false;
uint32_t cpuHighSince = 0, ramHighSince = 0, netDownSince = 0;
String alCpu, alRam, alRamu, alRamt, alDisk, alBat;

void alertsClear() {
  alertMask = alertSeen = 0;
  cpuHighSince = ramHighSince = netDownSince = 0;
}

void alertsUpdate(const String& s) {
  uint32_t now = millis();
  alCpu = val(s, "cpu"); alRam = val(s, "ram"); alRamu = val(s, "ramu"); alRamt = val(s, "ramt");
  alDisk = val(s, "disk"); alBat = val(s, "bat");
  String inetok = val(s, "inetok"), batst = val(s, "batst");

  if (alCpu.length() && alCpu.toInt() >= ALERT_CPU) { if (!cpuHighSince) cpuHighSince = now ? now : 1; }
  else cpuHighSince = 0;
  if (alRam.length() && alRam.toInt() >= ALERT_RAM) { if (!ramHighSince) ramHighSince = now ? now : 1; }
  else ramHighSince = 0;
  if (inetok == "0") { if (!netDownSince) netDownSince = now ? now : 1; }
  else netDownSince = 0;

  uint8_t m = 0;
  if (cpuHighSince && now - cpuHighSince >= ALERT_HOLD_MS) m |= AL_CPU;
  if (ramHighSince && now - ramHighSince >= ALERT_HOLD_MS) m |= AL_RAM;
  if (alDisk.length() && alDisk.toInt() >= ALERT_DISK) m |= AL_DISK;
  if (alBat.length() && alBat.toInt() <= ALERT_BAT && batst == "On battery") m |= AL_BAT;
  if (netDownSince && now - netDownSince >= NET_DOWN_MS) m |= AL_NET;

  if (m & ~alertSeen) alertJump = true;   // a new alert: show it straight away
  alertSeen = m;
  alertMask = m;
}

void alertRow(int& y, const char* title, const String& detail) {
  tft.fillRect(12, y, 6, 42, C_RED);
  tft.setTextDatum(top_left);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.setTextColor(TFT_WHITE);
  tft.drawString(title, 28, y);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextColor(C_LABEL);
  tft.drawString(detail.c_str(), 28, y + 26);
  y += 52;
}

void alertDraw() {
  alertDrawn = alertMask;
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(0, 0, 480, 44, C_RED);
  tft.setFont(&fonts::FreeSansBold18pt7b);
  tft.setTextDatum(middle_center);
  tft.setTextColor(TFT_WHITE);
  tft.drawString("ALERT", 240, 23);
  int y = 64;
  if (alertMask & AL_CPU) alertRow(y, "CPU very busy", alCpu + "% for over " + String(ALERT_HOLD_MS / 1000) + " seconds");
  if (alertMask & AL_RAM) alertRow(y, "Memory almost full", alRam + "% used (" + alRamu + " of " + alRamt + " GB)");
  if (alertMask & AL_DISK) alertRow(y, "Disk C: almost full", alDisk + "% used");
  if (alertMask & AL_BAT) alertRow(y, "Battery low", alBat + "%, on battery - plug in the charger");
  if (alertMask & AL_NET) alertRow(y, "Internet down", "No reply for over " + String(NET_DOWN_MS / 1000) + " seconds");
}

// ---------------------------------------------------------------- RGB LED
// Priority: alert (red strobe) > namaz time (white glow) > before namaz (green breathe)
//           > touch pad (blue blink) > music playing (cyan breathe) > off
uint32_t ledBlinkUntil = 0;

// Colour modes for the kids: hold any two pads together to switch. Remembered after power off.
enum { KM_OFF, KM_MANIHA, KM_ABIHA, KM_UMAR, KM_RAINBOW, KM_CANDY, KM_SPARKLE, KM_COUNT };
const char* KM_NAME[KM_COUNT] = {"Normal lights", "Maniha mode", "Abiha mode", "Umar mode", "Rainbow", "Candy", "Sparkle"};
int kidMode = KM_OFF;
Preferences prefs;
uint8_t ledR = 1, ledG = 1, ledB = 1;   // last written, so we only write on a change

void ledSet(int r, int g, int b) {
  if (r == ledR && g == ledG && b == ledB) return;
  ledR = r; ledG = g; ledB = b;
  rgbLedWrite(LED_PIN, r, g, b);
}

// Hue 0-359 to colour at brightness v (0-255)
void hsv(int h, int v, int& r, int& g, int& b) {
  h = ((h % 360) + 360) % 360;
  int x = v * (60 - abs(h % 120 - 60)) / 60;
  if (h < 60) { r = v; g = x; b = 0; }
  else if (h < 120) { r = x; g = v; b = 0; }
  else if (h < 180) { r = 0; g = v; b = x; }
  else if (h < 240) { r = 0; g = x; b = v; }
  else if (h < 300) { r = x; g = 0; b = v; }
  else { r = v; g = 0; b = x; }
}

// 0..1, smooth up and down over period ms
float breathe(uint32_t period) {
  float ph = (millis() % period) / (float)period;
  return 0.5f - 0.5f * cos(ph * 6.2831853f);
}

// Minutes from now to the nearest namaz (not sunrise): >0 before it, <=0 after it started
void namazOffsets(int& minsTo, int& minsSince) {
  minsTo = 9999;
  minsSince = 9999;
  if (!timeValid()) return;
  time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  computeDays(t);
  int nowMin = t.tm_hour * 60 + t.tm_min;
  for (int i = 0; i < 6; i++) {
    if (i == 1) continue;   // sunrise is not a prayer
    int d = evMin(today, i) - nowMin;
    if (d > 0 && d < minsTo) minsTo = d;
    if (d <= 0 && -d < minsSince) minsSince = -d;
  }
  int dF = tomorrow.fajr + 1440 - nowMin;
  if (dF < minsTo) minsTo = dF;
}

void ledTick(bool laptop) {
  static uint32_t last = 0;
  if (millis() - last < 20) return;   // 50 updates a second is plenty
  last = millis();

  if (alertMask) {   // three quick red flashes, then a pause
    uint32_t ph = millis() % 1200;
    bool on = ph < 70 || (ph >= 180 && ph < 250) || (ph >= 360 && ph < 430);
    int bright = LED_MAX * 2 > 255 ? 255 : LED_MAX * 2;   // alerts a bit brighter
    ledSet(on ? bright : 0, 0, 0);
    return;
  }
  int to, since;
  namazOffsets(to, since);
  if (since < LED_GLOW_MIN) {   // namaz time: soft white, gently pulsing
    int v = LED_MAX * (0.5f + 0.5f * breathe(6000));
    ledSet(v, v, v * 9 / 10);
    return;
  }
  if (to <= LED_PRE_MIN) {      // getting close: slow green breathe
    ledSet(0, LED_MAX * breathe(4000), 0);
    return;
  }
  if (millis() < ledBlinkUntil) {
    ledSet(0, 0, LED_MAX);
    return;
  }
  if (kidMode != KM_OFF) {
    int r = 0, g = 0, b = 0;
    float k = 0.25f + 0.75f * breathe(3000);
    if (kidMode == KM_MANIHA) { r = LED_MAX * k; g = LED_MAX * k * 0.12f; b = LED_MAX * k * 0.55f; }   // pink
    else if (kidMode == KM_ABIHA) { r = LED_MAX * k * 0.55f; g = 0; b = LED_MAX * k; }               // purple
    else if (kidMode == KM_UMAR) { r = 0; g = LED_MAX * k * 0.25f; b = LED_MAX * k; }                 // blue
    else if (kidMode == KM_RAINBOW) hsv(millis() / 25, LED_MAX, r, g, b);                           // all colours
    else if (kidMode == KM_CANDY) hsv(275 + 55 * sin(millis() / 1300.0f), LED_MAX, r, g, b);        // pink-purple-blue
    else {                                                                                          // sparkle
      static uint32_t nextTwinkle = 0;
      static int sh = 0;
      static float level = 0;
      if (millis() >= nextTwinkle) {
        nextTwinkle = millis() + 90;
        if (random(100) < 30) { sh = random(360); level = 1; }
        else level *= 0.55f;
      }
      hsv(sh, LED_MAX * 2 > 255 ? 255 : LED_MAX * 2, r, g, b);
      r *= level; g *= level; b *= level;
    }
    ledSet(r, g, b);
    return;
  }
  if (laptop && val(latest, "ms") == "playing") {
    int v = LED_MAX * breathe(3000);
    ledSet(0, v * 7 / 10, v);
    return;
  }
  ledSet(0, 0, 0);
}

// ---------------------------------------------------------------- storage (pictures, cards, GIFs)
// run.bat keeps the board's storage the same as the laptop's panel\content folders, over the USB
// cable. Folders on the board:  /p pictures (JPG)   /a Ayah cards (JPG)   /h Hadith cards (JPG)   /g GIFs
// Commands from the laptop, one line each. Every reply starts with "Z|":
//   Q|                list the files       -> Z|f|<path>|<size> ... then Z|end|<used>|<total>
//   F|<path>|<size>   start a file         -> Z|k|0
//   D|<base64>        next piece           -> Z|k|<bytes so far>
//   E|<crc32 hex>     finish: check + keep -> Z|ok   (or Z|err|<why>, and the file is dropped)
//   X|<path>          delete a file        -> Z|ok
//   R|                files changed: read the lists again -> Z|ok
// A file is written as <path>.tmp and only renamed when its size and checksum are right, so a
// pulled cable never leaves half a picture on screen.
const int LIST_MAX = 100;
String pList[LIST_MAX], aList[LIST_MAX], hList[LIST_MAX], gList[LIST_MAX];
int pCount = 0, aCount = 0, hCount = 0, gCount = 0;
bool storeOk = false;

void gifStop();   // in the GIF section below

String baseName(const String& n) {
  int s = n.lastIndexOf('/');
  return s >= 0 ? n.substring(s + 1) : n;
}

int scanDir(const char* dir, String* out) {
  int n = 0;
  File d = LittleFS.open(dir);
  if (!d || !d.isDirectory()) return 0;
  for (File f = d.openNextFile(); f && n < LIST_MAX; f = d.openNextFile()) {
    if (f.isDirectory()) continue;
    String nm = baseName(f.name());
    if (nm.endsWith(".tmp")) continue;
    out[n++] = String(dir) + "/" + nm;
  }
  for (int i = 1; i < n; i++) {               // name order (the laptop numbers them 001-, 002- ...)
    String k = out[i];
    int j = i - 1;
    while (j >= 0 && out[j] > k) { out[j + 1] = out[j]; j--; }
    out[j + 1] = k;
  }
  return n;
}

void storeScan() {
  pCount = scanDir("/p", pList);
  aCount = scanDir("/a", aList);
  hCount = scanDir("/h", hList);
  gCount = scanDir("/g", gList);
  Serial.printf("panel: storage has %d pictures, %d ayah, %d hadith, %d GIFs (%u of %u KB used)\n",
                pCount, aCount, hCount, gCount,
                (unsigned)(LittleFS.usedBytes() / 1024), (unsigned)(LittleFS.totalBytes() / 1024));
}

void storeBegin() {
  // true = format if it can't be read: the first start after the new storage layout
  // (partitions.csv) starts empty, and run.bat fills it again.
  storeOk = LittleFS.begin(true);
  if (!storeOk) {
    Serial.println("panel: storage could not be started");
    return;
  }
  LittleFS.mkdir("/p");
  LittleFS.mkdir("/a");
  LittleFS.mkdir("/h");
  LittleFS.mkdir("/g");
  storeScan();
}

// Same CRC-32 as Python's zlib.crc32, so the laptop can check every file.
uint32_t crcAdd(uint32_t c, const uint8_t* p, size_t n) {
  c = ~c;
  while (n--) {
    c ^= *p++;
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}

int b64val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

// Decodes base64 into out (room for max bytes). Returns the byte count, or -1 if it isn't valid.
int b64decode(const char* s, int len, uint8_t* out, int max) {
  uint32_t acc = 0;
  int bits = 0, n = 0;
  for (int i = 0; i < len; i++) {
    if (s[i] == '=') break;
    int v = b64val(s[i]);
    if (v < 0) return -1;
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (n >= max) return -1;
      out[n++] = (uint8_t)(acc >> bits);
    }
  }
  return n;
}

// Only our four folders (and old GIFs in the top folder, for deleting), short plain names.
bool pathOk(const String& p, bool forWrite) {
  if (p.length() < 4 || p.length() > 48 || p.indexOf("..") >= 0) return false;
  for (unsigned i = 0; i < p.length(); i++) {
    char c = p[i];
    if (!isalnum((unsigned char)c) && c != '/' && c != '.' && c != '-' && c != '_') return false;
  }
  if (p.startsWith("/p/") || p.startsWith("/a/") || p.startsWith("/h/") || p.startsWith("/g/"))
    return p.indexOf('/', 3) < 0;
  return !forWrite && p.lastIndexOf('/') == 0;
}

File rxFile;
String rxPath;
bool rxOpen = false;
uint32_t rxSize = 0, rxGot = 0, rxCrc = 0, rxLast = 0;
uint8_t rxBuf[800];

void rxAbort() {
  if (!rxOpen) return;
  rxFile.close();
  LittleFS.remove(rxPath + ".tmp");
  rxOpen = false;
}

void zErr(const char* why) {
  rxAbort();
  Serial.printf("Z|err|%s\n", why);
}

void listFiles(const char* dir) {
  File d = LittleFS.open(dir);
  if (!d || !d.isDirectory()) return;
  String pre = strcmp(dir, "/") == 0 ? String("/") : String(dir) + "/";
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    if (f.isDirectory()) continue;
    Serial.printf("Z|f|%s|%u\n", (pre + baseName(f.name())).c_str(), (unsigned)f.size());
  }
}

void fileCmd(const String& l) {
  if (!storeOk) { zErr("no storage"); return; }
  char c = l[0];
  if (c == 'Q') {
    rxAbort();
    listFiles("/");
    listFiles("/p");
    listFiles("/a");
    listFiles("/h");
    listFiles("/g");
    Serial.printf("Z|end|%u|%u\n", (unsigned)LittleFS.usedBytes(), (unsigned)LittleFS.totalBytes());
  } else if (c == 'F') {
    rxAbort();
    int bar = l.indexOf('|', 2);
    if (bar < 0) { zErr("bad start"); return; }
    rxPath = l.substring(2, bar);
    rxSize = (uint32_t)l.substring(bar + 1).toInt();
    if (!pathOk(rxPath, true)) { zErr("bad name"); return; }
    if (rxSize == 0 || rxSize > LittleFS.totalBytes()) { zErr("bad size"); return; }
    rxFile = LittleFS.open(rxPath + ".tmp", "w");
    if (!rxFile) { zErr("can't write"); return; }
    rxOpen = true;
    rxGot = rxCrc = 0;
    rxLast = millis();
    Serial.print("Z|k|0\n");
  } else if (c == 'D') {
    if (!rxOpen) { zErr("no file"); return; }
    int n = b64decode(l.c_str() + 2, (int)l.length() - 2, rxBuf, sizeof(rxBuf));
    if (n < 0 || rxGot + (uint32_t)n > rxSize) { zErr("bad piece"); return; }
    if (rxFile.write(rxBuf, n) != (size_t)n) { zErr("storage full"); return; }
    rxCrc = crcAdd(rxCrc, rxBuf, n);
    rxGot += n;
    rxLast = millis();
    Serial.printf("Z|k|%u\n", (unsigned)rxGot);
  } else if (c == 'E') {
    if (!rxOpen) { zErr("no file"); return; }
    rxFile.close();
    rxOpen = false;
    uint32_t want = (uint32_t)strtoul(l.c_str() + 2, nullptr, 16);
    String tmp = rxPath + ".tmp";
    if (rxGot != rxSize || rxCrc != want) {
      LittleFS.remove(tmp);
      Serial.print("Z|err|checksum\n");
      return;
    }
    if (rxPath.startsWith("/g/")) gifStop();     // don't replace a GIF while it plays
    LittleFS.remove(rxPath);
    if (!LittleFS.rename(tmp, rxPath)) {
      LittleFS.remove(tmp);
      Serial.print("Z|err|can't keep\n");
      return;
    }
    Serial.print("Z|ok\n");
  } else if (c == 'X') {
    String p = l.substring(2);
    if (!pathOk(p, false)) { zErr("bad name"); return; }
    if (p.startsWith("/g/") || p.lastIndexOf('/') == 0) gifStop();
    LittleFS.remove(p);
    Serial.print("Z|ok\n");
  } else if (c == 'R') {
    storeScan();
    Serial.print("Z|ok\n");
  }
}

// ---------------------------------------------------------------- pictures
int photoIndex = -1;

void drawPhoto() {
  if (pCount <= 0) return;
  photoIndex = (photoIndex + 1) % pCount;   // next picture each time
  // Straight from storage to the screen: a full-screen sprite (300 KB) doesn't fit without PSRAM.
  if (!tft.drawJpgFile(LittleFS, pList[photoIndex].c_str(), 0, 0)) {
    tft.fillScreen(TFT_BLACK);
    Serial.printf("panel: can't show %s\n", pList[photoIndex].c_str());
  }
}

// ---------------------------------------------------------------- Ayah / Hadith of the day
// One card of each per day (picked by the date), the same all day; the list then repeats.
void drawDeen(bool ayah) {
  int n = ayah ? aCount : hCount;
  if (n <= 0) return;
  time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  long day = civilDay(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
  const String& p = ayah ? aList[day % n] : hList[day % n];
  if (!tft.drawJpgFile(LittleFS, p.c_str(), 0, 0)) {
    tft.fillScreen(TFT_BLACK);
    Serial.printf("panel: can't show %s\n", p.c_str());
  }
}

// ---------------------------------------------------------------- dollar rate
// Mid-market USD -> PKR from ExchangeRate-API (updated once a day), plus the POC rate (x 0.97).
// From run.bat ("usd=rate,unixtime") or, without the laptop, over the hotspot. The last rate is
// kept in flash, so it shows after a restart too, always with the date and time of the rate.
const float POC_FACTOR = 0.97f;
float usdPkr = 0;
time_t usdAt = 0;           // when ExchangeRate-API updated this rate
time_t usdDrawn = -1;
uint32_t usdTriedMs = 0;

void usdSet(float r, time_t at) {
  if (r < 50 || r > 2000 || at < 1735689600) return;
  if (at == usdAt && r == usdPkr) return;
  usdPkr = r;
  usdAt = at;
  prefs.putFloat("usd", usdPkr);
  prefs.putULong("usdt", (uint32_t)usdAt);
}

void usdFromLaptop(const String& v) {
  int c = v.indexOf(',');
  if (c < 0) return;
  usdSet(v.substring(0, c).toFloat(), (time_t)v.substring(c + 1).toInt());
}

long jsonLong(const String& j, const char* key) {
  String k = String("\"") + key + "\":";
  int i = j.indexOf(k);
  return i < 0 ? 0 : j.substring(i + k.length(), i + k.length() + 14).toInt();
}

void usdFetchBoardIfDue() {
  if (!strlen(RATE_API_KEY)) return;
  bool stale = !usdPkr || time(nullptr) - usdAt > 24 * 3600;   // a new rate comes once a day
  if (!stale || (usdTriedMs && millis() - usdTriedMs < 3UL * 3600 * 1000)) return;
  usdTriedMs = millis() ? millis() : 1;
  char url[160];
  snprintf(url, sizeof(url), "https://v6.exchangerate-api.com/v6/%s/latest/USD", RATE_API_KEY);
  // The rate service is HTTPS only. The board doesn't carry certificates, so the connection is
  // encrypted but the server isn't verified. At stake: this free key and the displayed rate.
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) return;
  int code = http.GET();
  String j = code == 200 ? http.getString() : String();
  http.end();
  if (code != 200 || j.indexOf("\"result\":\"success\"") < 0) {
    Serial.printf("panel: dollar rate failed (%d)\n", code);   // never print the URL: it holds the key
    return;
  }
  int c = j.indexOf("\"conversion_rates\":{");
  bool ok = true;
  float r = c < 0 ? 0 : jsonNum(j, c, "PKR", ok);
  if (!ok) return;
  usdSet(r, (time_t)jsonLong(j, "time_last_update_unix"));
  Serial.println("panel: dollar rate updated");
}

String rupees(float v) {
  char b[24];
  snprintf(b, sizeof(b), "Rs %.2f", v);
  return String(b);
}

void usdDraw() {
  usdDrawn = usdAt;
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(top_left);
  tft.setTextSize(1);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.setTextColor(C_CYAN, TFT_BLACK);
  tft.drawString("US DOLLAR", 14, 10);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextColor(C_DIM, TFT_BLACK);
  tft.setTextDatum(top_right);
  tft.drawString("mid-market rate", 466, 14);
  tft.drawFastHLine(14, 42, 452, C_LINE);

  tft.setTextDatum(middle_center);
  tft.setFont(&fonts::FreeSansBold24pt7b);
  tft.setTextSize(1.7);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(rupees(usdPkr), 240, 108);
  tft.setTextSize(1);

  tft.setFont(&fonts::FreeSans12pt7b);
  tft.setTextColor(C_LABEL, TFT_BLACK);
  tft.drawString("POC rate (x 0.97)", 240, 180);
  tft.setFont(&fonts::FreeSansBold24pt7b);
  tft.setTextColor(C_AMBER, TFT_BLACK);
  tft.drawString(rupees(usdPkr * POC_FACTOR), 240, 222);

  tft.drawFastHLine(14, 262, 452, C_LINE);
  char when[48];
  tm t;
  localtime_r(&usdAt, &t);
  strftime(when, sizeof(when), "Rate of %a %d %b, %I:%M %p", &t);
  bool old = time(nullptr) - usdAt > 48 * 3600;
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextDatum(middle_left);
  tft.setTextColor(old ? C_RED : C_DIM, TFT_BLACK);
  tft.drawString(old ? String(when) + "  (OLD)" : String(when), 14, 290);
  tft.setTextDatum(middle_right);
  tft.setTextColor(C_DIM, TFT_BLACK);
  tft.drawString("ExchangeRate-API", 466, 290);
}

// ---------------------------------------------------------------- GIF screen
// Plays the GIFs from the board's storage (/g, copied by run.bat from panel\content\gifs), one per turn,
// looping for the normal 10 seconds. Frames are drawn one at a time from loop(), so the pads and
// the laptop link keep working while it plays.
#if HAVE_GIF
AnimatedGIF gif;
File gifFile;
int gifIdx = 0, gifX = 0, gifY = 0;
bool gifOpen = false;
uint32_t gifNextFrame = 0;
uint16_t gifLine[480];

void* gifOpenCb(const char* fn, int32_t* size) {
  gifFile = LittleFS.open(fn, "r");
  if (!gifFile) return nullptr;
  *size = gifFile.size();
  return &gifFile;
}
void gifCloseCb(void* h) {
  if (h) ((File*)h)->close();
}
int32_t gifReadCb(GIFFILE* pf, uint8_t* buf, int32_t len) {
  File* f = (File*)pf->fHandle;
  int32_t left = pf->iSize - pf->iPos;
  if (len > left) len = left;
  if (len <= 0) return 0;
  int32_t n = f->read(buf, len);
  pf->iPos = (int32_t)f->position();
  return n;
}
int32_t gifSeekCb(GIFFILE* pf, int32_t pos) {
  File* f = (File*)pf->fHandle;
  f->seek(pos);
  pf->iPos = (int32_t)f->position();
  return pf->iPos;
}
void gifDrawCb(GIFDRAW* d) {
  int y = d->iY + d->y + gifY;
  if (y < 0 || y >= 320) return;
  int w = d->iWidth, x0 = d->iX + gifX;
  if (x0 + w > 480) w = 480 - x0;
  if (w <= 0) return;
  uint8_t* px = d->pPixels;
  uint16_t* pal = d->pPalette;
  if (d->ucDisposalMethod == 2) {            // "restore to background"
    for (int x = 0; x < w; x++) if (px[x] == d->ucTransparent) px[x] = d->ucBackground;
    d->ucHasTransparency = 0;
  }
  if (d->ucHasTransparency) {                // draw only the non-transparent runs
    uint8_t tr = d->ucTransparent;
    int x = 0;
    while (x < w) {
      while (x < w && px[x] == tr) x++;
      int start = x, n = 0;
      while (x < w && px[x] != tr) gifLine[n++] = pal[px[x++]];
      if (n) tft.pushImage(x0 + start, y, n, 1, gifLine);
    }
  } else {
    for (int x = 0; x < w; x++) gifLine[x] = pal[px[x]];
    tft.pushImage(x0, y, w, 1, gifLine);
  }
}

void gifBegin() {
  gif.begin(BIG_ENDIAN_PIXELS);    // LovyanGFX takes 16-bit pixels byte-swapped; little-endian gave wrong colours
}

bool gifStart() {
  if (!gCount) return false;
  const char* name = gList[gifIdx % gCount].c_str();
  if (!gif.open(name, gifOpenCb, gifCloseCb, gifReadCb, gifSeekCb, gifDrawCb)) {
    Serial.printf("panel: can't play %s\n", name);
    gifIdx++;
    return false;
  }
  gifX = (480 - gif.getCanvasWidth()) / 2;     // smaller GIFs sit in the middle
  gifY = (320 - gif.getCanvasHeight()) / 2;
  if (gifX < 0) gifX = 0;
  if (gifY < 0) gifY = 0;
  tft.fillScreen(TFT_BLACK);
  gifOpen = true;
  gifNextFrame = millis();
  return true;
}

void gifTick() {
  if (!gifOpen || (long)(millis() - gifNextFrame) < 0) return;
  int wait = 0;
  tft.startWrite();
  int r = gif.playFrame(false, &wait);
  tft.endWrite();
  if (r == 0) gif.reset();                     // last frame: loop again
  if (r < 0) { gif.close(); gifOpen = false; return; }
  gifNextFrame = millis() + (wait > 10 ? wait : 40);
}

void gifStop() {
  if (!gifOpen) return;
  gif.close();
  gifOpen = false;
  gifIdx = (gifIdx + 1) % (gCount ? gCount : 1);   // next GIF next time
}
#else
void gifBegin() {}
bool gifStart() { return false; }
void gifTick() {}
void gifStop() {}
#endif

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
  toastIn(msg, C_HILITE);
}

void toastIn(const char* msg, uint16_t bg) {
  tft.fillRoundRect(130, 270, 220, 40, 8, bg);
  tft.setTextDatum(middle_center);
  tft.setTextColor(TFT_WHITE);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.drawString(msg, 240, 290);
  toastUntil = millis() + 1500;
}

void padTap(int i) {
  ledBlinkUntil = millis() + 150;
  if (i == 0) {
    skipNow = true;
  } else if (i == 1) {
    Serial.print("B|media=play_pause\n");   // run.bat's app presses play/pause on the laptop
  } else {
    Serial.print("B|media=vol_up\n");
  }
}

void padHold(int i) {
  ledBlinkUntil = millis() + 150;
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

void kidModeNext() {
  kidMode = (kidMode + 1) % KM_COUNT;
  prefs.putUChar("kid", kidMode);
  uint16_t bg = kidMode == KM_MANIHA ? tft.color565(214, 51, 132)
              : kidMode == KM_ABIHA  ? tft.color565(120, 60, 200)
              : kidMode == KM_UMAR   ? tft.color565(30, 90, 210)
              : kidMode == KM_OFF    ? C_HILITE
                                     : tft.color565(40, 90, 160);
  if (!screenOff) toastIn(KM_NAME[kidMode], bg);
}

void padsTick() {
  uint32_t now = millis();
  bool on[3];
  for (int i = 0; i < 3; i++) on[i] = digitalRead(PAD_IO[i]) == HIGH;

  // Any two pads held together for 1 s: next colour mode. The pads' own actions are skipped.
  static bool combo = false, comboFired = false;
  static uint32_t comboSince = 0;
  int count = on[0] + on[1] + on[2];
  if (count >= 2) {
    if (!combo) {
      combo = true;
      comboFired = false;
      comboSince = now;
      for (int i = 0; i < 3; i++) if (on[i]) padHeld[i] = true;   // releasing them later is not a tap
    } else if (!comboFired && now - comboSince >= HOLD_MS) {
      comboFired = true;
      kidModeNext();
    }
  } else if (count == 0) {
    combo = false;
  }

  for (int i = 0; i < 3; i++) {
    if (combo) {                    // all pads belong to the combo until every pad is released
      if (on[i]) padHeld[i] = true;
      padDown[i] = on[i];
      continue;
    }
    if (on[i] && !padDown[i]) {
      padDown[i] = true;
      padHeld[i] = false;
      padSince[i] = now;
    } else if (on[i] && !padHeld[i] && now - padSince[i] >= HOLD_MS) {
      padHeld[i] = true;
      padHold(i);                           // fires while still touching, so you feel it happen
    } else if (on[i] && padHeld[i] && i == 2 && now >= padRepeat) {
      Serial.print("B|media=vol_down\n");  // pad 3 held: one step down every 0.3 s
      padRepeat = now + 300;
    } else if (!on[i] && padDown[i]) {
      padDown[i] = false;
      if (!padHeld[i] && now - padSince[i] >= 30) padTap(i);   // ignore blips under 30 ms
    }
  }
}

// The screens to cycle through right now, in order.
int buildCycle(bool laptop, Mode* list) {
  int n = 0;
  if (alertMask) list[n++] = M_ALERT;
  if (laptop) list[n++] = M_STATUS;
  if (timeValid()) list[n++] = M_NAMAZ;
  else if (!laptop) list[n++] = M_NOTIME;
  if (timeValid()) list[n++] = M_CLOCK;
  if (timeValid() && aCount > 0) list[n++] = M_AYAH;     // needs the date to pick today's card
  if (timeValid() && hCount > 0) list[n++] = M_HADITH;
  if (weatherFresh()) list[n++] = M_WEATHER;
  if (usdPkr > 0 && timeValid()) list[n++] = M_USD;
  if (gCount > 0) list[n++] = M_GIF;
  if (pCount > 0) list[n++] = M_PHOTO;
  return n;
}

void setup() {
  // The laptop's line is now over 300 bytes (weather added). The default USB receive buffer is
  // 256 bytes, so while the screen was busy drawing the end of each line was lost and the panel
  // never saw the laptop. A bigger buffer fixes that.
  Serial.setRxBufferSize(4096);
  rxLine.reserve(1100);     // file pieces from the laptop are about 1 KB per line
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
  prefs.begin("panel", false);
  kidMode = prefs.getUChar("kid", KM_OFF) % KM_COUNT;
  usdPkr = prefs.getFloat("usd", 0);
  usdAt = (time_t)prefs.getULong("usdt", 0);
  storeBegin();
  gifBegin();
  wifiStart();   // only if Wi-Fi is set up in secrets.h
}

void loop() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') {
      if (rxLine.startsWith("S|")) {
        latest = rxLine;
        haveNew = true;
      } else if (rxLine.length() >= 2 && rxLine[1] == '|' && strchr("QFDEXR", rxLine[0])) {
        fileCmd(rxLine);            // a file from the laptop's panel\content folders
        lastData = millis();        // the laptop is there, even while it sends files instead of stats
        waiting = false;
      }
      rxLine = "";
    } else if (c != '\r' && rxLine.length() < 1100) {
      rxLine += c;
    }
  }
  if (rxOpen && millis() - rxLast > 10000) rxAbort();   // the laptop stopped half way: drop that file

  bool fresh = haveNew;
  if (haveNew) {
    haveNew = false;
    lastData = millis();
    waiting = false;
    setTimeFromLaptop(val(latest, "epoch"));
    weatherFromLaptop(val(latest, "w"), val(latest, "wat"));
    usdFromLaptop(val(latest, "usd"));
    alertsUpdate(latest);
  }
  if (!waiting && millis() - lastData > 4000) waiting = true;
  bool laptop = !waiting;
  if (!laptop && alertMask) alertsClear();   // alerts are about the laptop
  static uint32_t lastLoc = 0;
  if (laptop && (!lastLoc || millis() - lastLoc > 60000)) {
    lastLoc = millis() ? millis() : 1;
    Serial.printf("L|lat=%.4f|lng=%.4f\n", LAT, LNG);   // so run.bat fetches weather for this city
  }
  if (!laptop) lastLoc = 0;
  wifiTick(laptop);
  padsTick();
  ledTick(laptop);

  if (screenOff) {                // pad 3: screen stays black until tapped again
    delay(10);
    return;
  }

  // Which screen? Laptop: stats -> namaz -> picture. USB power only: namaz -> picture.
  Mode cycle[12];
  int n = buildCycle(laptop, cycle);
  int at = -1;
  for (int i = 0; i < n; i++) if (cycle[i] == mode) at = i;
  Mode want;
  if (at < 0) want = cycle[0];                                   // first start, or laptop came/went
  else if (n > 1 && (skipNow || (!frozen && millis() - modeSince >= SWITCH_MS))) want = cycle[(at + 1) % n];
  else if (skipNow && mode == M_PHOTO) { drawPhoto(); modeSince = millis(); want = mode; }   // only pictures: next one
  else want = mode;
  skipNow = false;
  static bool hadLaptop = false;
  if (laptop && !hadLaptop) want = M_STATUS;   // run.bat just started: show the stats straight away
  hadLaptop = laptop;
  if (alertJump) {
    alertJump = false;
    if (alertMask) want = M_ALERT;
  }
  if (want == M_ALERT && mode == M_ALERT && alertMask != alertDrawn) mode = M_NONE;   // alerts changed

  // A message from pad 1 hold: put the screen back after it has been seen.
  if (toastUntil && millis() > toastUntil) {
    toastUntil = 0;
    if (want == mode) mode = M_NONE;   // forces a full redraw below
  }

  if (want != mode) {
    if (mode == M_GIF) gifStop();
    mode = want;
    modeSince = millis();
    if (mode == M_STATUS) {
      drawFrame();
      if (latest.length()) drawData(latest);
    } else if (mode == M_NAMAZ) {
      namazFrame();
    } else if (mode == M_PHOTO) {
      drawPhoto();
    } else if (mode == M_CLOCK) {
      clockFrame();
    } else if (mode == M_WEATHER) {
      weatherDraw();
    } else if (mode == M_AYAH || mode == M_HADITH) {
      drawDeen(mode == M_AYAH);
    } else if (mode == M_USD) {
      usdDraw();
    } else if (mode == M_GIF) {
      if (!gifStart()) modeSince = 0;          // couldn't play: move on at once
    } else if (mode == M_ALERT) {
      alertDraw();
    } else {
      drawNoTime();
    }
  } else if (mode == M_STATUS && fresh) {
    drawData(latest);
  } else if (mode == M_WEATHER && wx.at != wxDrawn) {
    weatherDraw();   // new weather arrived while it's on screen
  } else if (mode == M_USD && usdAt != usdDrawn) {
    usdDraw();       // a new rate arrived while it's on screen
  }
  if (mode == M_GIF) gifTick();
  if (mode == M_NAMAZ) namazTick();
  if (mode == M_CLOCK) clockTick();
  if (!rxOpen) delay(10);   // while a file comes in, answer each piece at once
}
