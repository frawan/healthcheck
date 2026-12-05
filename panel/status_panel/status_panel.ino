// System Status panel - step 2: live data from the laptop over USB
// Board : ESP32-S3-DevKitC-1 / YD-ESP32-S3 (N8R2 or N16R8)
// Screen: 3.5" ILI9488 SPI 320x480 (KMRTM35018-SPI)
// Library: LovyanGFX
// Wiring: same as panel/hello_panel (see panel/README.md)
//
// The laptop app (app.py) sends one line per second, for example:
//   S|host=MYPC|time=16:30|cpu=23|ram=61|ramu=9.8|ramt=16|dn=12.5|up=1.2|inet=24|disk=54|...
// Empty value = not available. If nothing arrives for 4 seconds the panel shows "Waiting for laptop".
//
// Colours: always use uint16_t (RGB565) for colour variables. LovyanGFX reads uint32_t as RGB888,
// so TFT_RED stored in a uint32_t shows green.

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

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
      cfg.freq_write = 10000000;   // 10 MHz: forgiving of loose jumper wires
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
LGFX_Sprite gauge(&tft);

uint16_t C_DIM, C_TRACK, C_LINE, C_CYAN, C_GREEN, C_AMBER, C_RED;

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

// Cut text to fit a width, adding "..." when shortened
String fit(const String& t, int maxW) {
  if (tft.textWidth(t.c_str()) <= maxW) return t;
  String s = t;
  while (s.length() > 1 && tft.textWidth((s + "...").c_str()) > maxW) s.remove(s.length() - 1);
  return s + "...";
}

// ---------------------------------------------------------------- screens
void drawWaiting() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(middle_center);
  tft.setTextColor(C_CYAN);
  tft.setFont(&fonts::FreeSansBold18pt7b);
  tft.drawString("System Status", 240, 120);
  tft.setTextColor(TFT_WHITE);
  tft.setFont(&fonts::FreeSans12pt7b);
  tft.drawString("Waiting for the laptop...", 240, 175);
  tft.setTextColor(C_DIM);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.drawString("Start run.bat on the laptop. Close Arduino Serial Monitor.", 240, 215);
}

void drawFrame() {
  tft.fillScreen(TFT_BLACK);
  tft.drawFastHLine(0, 38, 480, C_LINE);
  tft.drawFastHLine(0, 206, 480, C_LINE);
  tft.drawFastVLine(318, 44, 156, C_LINE);
  tft.setTextDatum(top_left);
  tft.setTextColor(C_DIM);
  tft.setFont(&fonts::FreeSans9pt7b);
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
  gauge.setFont(&fonts::FreeSans9pt7b);
  gauge.setTextColor(C_DIM);
  gauge.drawString(label, cx, cy + 26);
  gauge.drawString(sub.c_str(), cx, 146);
  gauge.pushSprite(x, y);
}

// One label + value row in the right column
void row(int y, const char* label, const String& value, uint16_t col) {
  tft.fillRect(322, y, 158, 24, TFT_BLACK);
  tft.setTextDatum(top_left);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextColor(C_DIM);
  tft.drawString(label, 330, y + 3);
  tft.setTextDatum(top_right);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextColor(col);
  String shown = value.length() ? value : String("n/a");
  tft.drawString(shown.c_str(), 472, y + 3);
}

void drawData(const String& s) {
  // Header
  tft.fillRect(0, 0, 480, 37, TFT_BLACK);
  tft.setTextDatum(middle_left);
  tft.setTextColor(C_CYAN);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.drawString(val(s, "host").c_str(), 12, 19);
  tft.setTextDatum(middle_right);
  tft.setTextColor(TFT_WHITE);
  tft.drawString(val(s, "time").c_str(), 468, 19);

  // Gauges
  String ramu = val(s, "ramu"), ramt = val(s, "ramt");
  drawGauge(2, 44, "CPU", val(s, "cpu"), "");
  drawGauge(160, 44, "RAM", val(s, "ram"), ramu.length() ? String(ramu + " / " + ramt + " GB") : String(""));

  // Right column
  String dn = val(s, "dn"), up = val(s, "up"), inet = val(s, "inet");
  row(68, "Down", dn.length() ? String(dn + " Mbps") : String(""), TFT_WHITE);
  row(92, "Up", up.length() ? String(up + " Mbps") : String(""), TFT_WHITE);
  row(116, "Internet", inet.length() ? String(inet + " ms") : String("no reply"), inet.length() ? C_GREEN : C_AMBER);
  String disk = val(s, "disk");
  row(140, "Disk C:", disk.length() ? String(disk + "%") : String(""), disk.length() ? levelColour(disk.toInt()) : TFT_WHITE);
  String bat = val(s, "bat"), batst = val(s, "batst");
  if (bat.length()) {
    uint16_t bc = bat.toInt() <= 20 ? C_RED : TFT_WHITE;
    row(164, "Battery", String(bat + "% " + (batst == "Charging" ? "+" : "")), bc);
  } else {
    String gpu = val(s, "gpu");
    row(164, "GPU", gpu.length() ? String(gpu + "%") : String(""), TFT_WHITE);
  }

  // Now playing
  tft.fillRect(0, 232, 480, 88, TFT_BLACK);
  String app = val(s, "mapp"), st = val(s, "ms"), title = val(s, "mt"), artist = val(s, "ma");
  tft.fillRect(130, 210, 350, 20, TFT_BLACK);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextDatum(top_right);
  if (st.length()) {
    bool playing = (st == "playing");
    tft.setTextColor(playing ? C_GREEN : C_AMBER);
    st.toUpperCase();
    String head = app.length() ? String(st + "  -  " + app) : st;
    tft.drawString(head.c_str(), 468, 214);
  }
  tft.setTextDatum(top_left);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  if (title.length()) {
    tft.setTextColor(TFT_WHITE);
    tft.drawString(fit(title, 456).c_str(), 12, 244);
    tft.setFont(&fonts::FreeSans9pt7b);
    tft.setTextColor(C_DIM);
    tft.drawString(fit(artist, 456).c_str(), 12, 280);
  } else {
    tft.setTextColor(C_DIM);
    tft.drawString("Nothing playing", 12, 244);
  }
}

// ---------------------------------------------------------------- setup / loop
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("panel: starting");
  tft.init();
  tft.setRotation(1);   // landscape 480 x 320
  Serial.println("panel: screen started");

  C_DIM = tft.color565(140, 150, 170);
  C_TRACK = tft.color565(35, 42, 60);
  C_LINE = tft.color565(40, 48, 70);
  C_CYAN = tft.color565(34, 211, 238);
  C_GREEN = tft.color565(52, 211, 153);
  C_AMBER = tft.color565(251, 191, 36);
  C_RED = tft.color565(248, 113, 113);

  gauge.setColorDepth(16);
  bool ok = gauge.createSprite(156, 156);
  Serial.printf("panel: gauge sprite %s\n", ok ? "ok" : "FAILED");
  drawWaiting();
  Serial.println("panel: waiting screen drawn");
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

  if (haveNew) {
    haveNew = false;
    lastData = millis();
    if (waiting) {
      waiting = false;
      drawFrame();
    }
    drawData(latest);
  }

  if (!waiting && millis() - lastData > 4000) {
    waiting = true;
    drawWaiting();
  }
  delay(10);
}
