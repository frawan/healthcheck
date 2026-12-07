// Screen chip test: asks the screen's controller chip for its ID.
// Extra wire needed: screen SDO(MISO) -> ESP32 GPIO 13. All other wires as usual.
// Open Serial Monitor at 115200. A working ILI9488 answers "94 88" to the ID question.

#include <SPI.h>
#include "driver/gpio.h"

const int PIN_SCK = 12, PIN_MISO = 13, PIN_MOSI = 11, PIN_CS = 10, PIN_DC = 9, PIN_RST = 8;

void command(uint8_t c) {
  digitalWrite(PIN_DC, LOW);
  SPI.transfer(c);
  digitalWrite(PIN_DC, HIGH);
}

void readReg(uint8_t reg, int n, const char* name) {
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CS, LOW);
  command(reg);
  Serial.printf("%-28s (0x%02X):", name, reg);
  for (int i = 0; i < n; i++) Serial.printf(" %02X", SPI.transfer(0x00));
  Serial.println();
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

void sendOnly(uint8_t reg) {
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CS, LOW);
  command(reg);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  pinMode(PIN_CS, OUTPUT);  digitalWrite(PIN_CS, HIGH);
  pinMode(PIN_DC, OUTPUT);  digitalWrite(PIN_DC, HIGH);
  pinMode(PIN_RST, OUTPUT);
  SPI.begin(PIN_SCK, PIN_MISO, PIN_MOSI, -1);
  gpio_pullup_en((gpio_num_t)PIN_MISO);   // pull-up only (pinMode would detach SPI): unconnected MISO reads FF
}

void loop() {
  Serial.println();
  Serial.println("--- chip test ---");
  digitalWrite(PIN_RST, LOW);  delay(20);       // hardware reset of the screen
  digitalWrite(PIN_RST, HIGH); delay(150);
  readReg(0xD3, 4, "ID (expect xx 00 94 88)");
  readReg(0x04, 4, "Display ID");
  readReg(0x0A, 2, "Power mode, after reset");
  sendOnly(0x11); delay(150);                    // sleep out
  sendOnly(0x29); delay(50);                     // display on
  readReg(0x0A, 2, "Power mode, after wake-up");
  Serial.println("Power mode after wake-up should change (e.g. to 9C).");
  Serial.println("All FF = MISO wire not connected, or chip silent. All 00 = line held low: chip likely has no power (VCC).");
  delay(4000);
}
