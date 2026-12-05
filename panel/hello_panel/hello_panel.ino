// System Status panel - step 1: "hello" test
// Board : ESP32-S3-DevKitC-1 (N8R2 or N16R8)
// Screen: 3.5" ILI9488 SPI 320x480 (KMRTM35018-SPI)
// Library: LovyanGFX (install from Arduino Library Manager)
//
// What it does: shows colour bars, a title and a seconds counter, so we know
// the wiring, the screen and the board all work. Nothing is sent or received yet.
//
// Wiring (screen pin -> ESP32-S3 pin):
//   VCC  -> 3V3         GND  -> GND
//   CS   -> GPIO 10     RESET -> GPIO 8
//   D/C  -> GPIO 9      SDI(MOSI) -> GPIO 11
//   SCK  -> GPIO 12     LED  -> 3V3
//   SDO(MISO) and all T_ pins: leave unconnected

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

// Screen chip. Many red 3.5" boards sold as "ILI9488" really carry an ST7796.
// 0 = ILI9488 (this board, tested), 1 = ST7796 (blank white screen on this board).
#define USE_ST7796 0

static const int PIN_SCK = 12, PIN_MOSI = 11, PIN_DC = 9, PIN_CS = 10, PIN_RST = 8;

class LGFX : public lgfx::LGFX_Device {
#if USE_ST7796
  lgfx::Panel_ST7796 _panel;
#else
  lgfx::Panel_ILI9488 _panel;
#endif
  lgfx::Bus_SPI _bus;
 public:
  LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 10000000;   // slow and safe for jumper wires (raise later)
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = 0;         // DMA off: test for shifted colours on 3-byte pixels
      cfg.pin_sclk = PIN_SCK;
      cfg.pin_mosi = PIN_MOSI;
      cfg.pin_miso = -1;           // not connected (this screen's MISO misbehaves on a shared bus)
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
      cfg.invert = false;          // if colours look like a photo negative, change to true
      cfg.rgb_order = false;       // if red and blue are swapped, change to true
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};

LGFX tft;

void setup() {
  Serial.begin(115200);
  tft.init();
  tft.setRotation(1);              // landscape, 480 x 320

  // Colour test: each full-screen colour for 3 seconds, with its name written on it
  const uint32_t test[] = {TFT_RED, TFT_GREEN, TFT_BLUE, TFT_WHITE, TFT_BLACK};
  const char* testName[] = {"1 RED", "2 GREEN", "3 BLUE", "4 WHITE", "5 BLACK"};
  for (int i = 0; i < 5; i++) {
    tft.fillScreen(test[i]);
    tft.setTextColor(i == 3 ? TFT_BLACK : TFT_WHITE);
    tft.setTextDatum(middle_center);
    tft.setFont(&fonts::FreeSansBold24pt7b);
    tft.drawString(testName[i], 240, 160);
    Serial.printf("colour test: %s\n", testName[i]);
    delay(3000);
  }
  // Raw byte test: send bytes straight to the screen, no colour conversion.
  // Top 200 rows get the raw pattern; the label is written below it.
  struct Raw { const char* name; uint8_t b[3]; int n; };
  const Raw raw[] = {
    {"RAW A  FF 00 00", {0xFF, 0x00, 0x00}, 3},
    {"RAW B  00 FF 00", {0x00, 0xFF, 0x00}, 3},
    {"RAW C  00 00 FF", {0x00, 0x00, 0xFF}, 3},
    {"RAW D  F8 00 (2-byte)", {0xF8, 0x00, 0x00}, 2},
  };
  for (const Raw& r : raw) {
    tft.fillScreen(TFT_BLACK);
    tft.startWrite();
    tft.setWindow(0, 0, 479, 199);
    for (uint32_t i = 0; i < 480UL * 200UL; i++) {
      for (int k = 0; k < r.n; k++) tft.writeData(r.b[k]);
    }
    tft.endWrite();
    tft.setTextColor(TFT_WHITE);
    tft.setTextDatum(middle_center);
    tft.setFont(&fonts::FreeSansBold18pt7b);
    tft.drawString(r.name, 240, 260);
    Serial.printf("raw test: %s\n", r.name);
    delay(4000);
  }
  tft.fillScreen(TFT_BLACK);

  // Invert test: the screen's own chip turns black into white, no data from us.
  // White = red sub-pixels work. Cyan = the screen cannot show red (hardware fault).
  tft.invertDisplay(true);
  Serial.println("invert test: whole screen should be WHITE");
  delay(5000);
  tft.invertDisplay(false);
  tft.fillScreen(TFT_BLACK);

  // Colour bars: should read RED, GREEN, BLUE, WHITE from left to right
  const uint32_t colours[] = {TFT_RED, TFT_GREEN, TFT_BLUE, TFT_WHITE};
  const char* names[] = {"RED", "GREEN", "BLUE", "WHITE"};
  for (int i = 0; i < 4; i++) {
    tft.fillRect(i * 120, 0, 120, 60, colours[i]);
    tft.setTextColor(i == 3 ? TFT_BLACK : TFT_WHITE);
    tft.setTextDatum(middle_center);
    tft.setFont(&fonts::FreeSansBold9pt7b);
    tft.drawString(names[i], i * 120 + 60, 30);
  }

  tft.setTextDatum(top_left);
  tft.setTextColor(TFT_CYAN);
  tft.setFont(&fonts::FreeSansBold18pt7b);
  tft.drawString("Hello!", 20, 90);
  tft.setTextColor(TFT_WHITE);
  tft.setFont(&fonts::FreeSans12pt7b);
  tft.drawString("System Status panel - step 1", 20, 140);
  tft.setTextColor(TFT_DARKGREY);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.drawString("ESP32-S3 + ILI9488 3.5\" working", 20, 175);

  Serial.println("hello_panel: screen started");
}

void loop() {
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();

  // Seconds counter: proves the board keeps running and only part of the screen is redrawn
  char buf[32];
  snprintf(buf, sizeof(buf), "Running: %lu s", (unsigned long)(millis() / 1000));
  tft.fillRect(20, 240, 300, 40, TFT_BLACK);
  tft.setTextColor(TFT_GREEN);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.drawString(buf, 20, 245);
  Serial.println(buf);
}
