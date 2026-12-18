// Test for the azan speaker (DFPlayer Mini) and the front RGB light (HW-479), before any soldering.
// Board: ESP32S3 Dev Module, USB CDC On Boot: Enabled. Library: DFRobotDFPlayerMini (Library Manager).
//
// Wiring (jumper wires):
//   DFPlayer VCC  -> board 5Vin          DFPlayer GND -> board GND
//   DFPlayer RX   -> 1K resistor -> GPIO 18      DFPlayer TX -> GPIO 7
//   DFPlayer SPK1 / SPK2 -> the speaker's two pads (either way round)
//   HW-479 R -> GPIO 40, G -> GPIO 41, B -> GPIO 42, "-" (GND) -> board GND
//
// SD card (FAT32): folder "mp3" with your file named 0001.mp3 (and 0002.mp3 ... if you like).
//
// Serial Monitor at 115200: it says what it finds. Type 1 to play 0001.mp3, s to stop,
// + / - for volume. The light cycles red, green, blue, white while it runs.
#include <DFRobotDFPlayerMini.h>

const int DF_RX = 7;     // board receives here (from DFPlayer TX)
const int DF_TX = 18;    // board sends here (through 1K to DFPlayer RX)
const int LED_R = 40, LED_G = 41, LED_B = 42;
const int LED_MAX = 60;  // 0-255; kept low: the module has small resistors and it's bright
int volume = 15;         // 0-30; this speaker is 0.25 W, so stay at about half

HardwareSerial dfSerial(1);
DFRobotDFPlayerMini df;
bool dfOk = false;

void rgb(int r, int g, int b) {
  analogWrite(LED_R, r);
  analogWrite(LED_G, g);
  analogWrite(LED_B, b);
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("azan_test: starting");
  rgb(0, 0, 0);
  dfSerial.begin(9600, SERIAL_8N1, DF_RX, DF_TX);
  delay(1000);                      // the DFPlayer needs a moment after power-up
  dfOk = df.begin(dfSerial, true, true);
  if (!dfOk) {
    Serial.println("DFPlayer NOT found: check VCC/GND, RX/TX not swapped, SD card inserted.");
    return;
  }
  df.volume(volume);
  int files = df.readFileCounts();
  Serial.printf("DFPlayer OK. Files on SD: %d. Volume %d. Type 1 to play.\n", files, volume);
}

uint32_t lastLed = 0;
int step = 0;

void loop() {
  if (millis() - lastLed > 1000) {  // light test: red, green, blue, white, off
    lastLed = millis();
    const int c[5][3] = {{LED_MAX, 0, 0}, {0, LED_MAX, 0}, {0, 0, LED_MAX}, {LED_MAX, LED_MAX, LED_MAX}, {0, 0, 0}};
    rgb(c[step][0], c[step][1], c[step][2]);
    step = (step + 1) % 5;
  }
  if (Serial.available()) {
    char k = Serial.read();
    if (!dfOk) {
      Serial.println("DFPlayer not found (see message above).");
    } else if (k >= '1' && k <= '9') {
      df.playMp3Folder(k - '0');
      Serial.printf("Playing mp3/%04d.mp3\n", k - '0');
    } else if (k == 's') {
      df.stop();
      Serial.println("Stopped");
    } else if (k == '+' && volume < 30) {
      df.volume(++volume);
      Serial.printf("Volume %d\n", volume);
    } else if (k == '-' && volume > 0) {
      df.volume(--volume);
      Serial.printf("Volume %d\n", volume);
    }
  }
  if (dfOk && df.available() && df.readType() == DFPlayerPlayFinished) Serial.println("Finished playing");
}
