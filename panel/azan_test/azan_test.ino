// Test for the azan speaker (DFPlayer Mini) and the front RGB light (HW-479), before any soldering.
// Board: ESP32S3 Dev Module, USB CDC On Boot: Enabled. Library: DFRobotDFPlayerMini (Library Manager).
//
// Wiring (jumper wires):
//   DFPlayer VCC  -> board 5Vin          DFPlayer GND -> board GND
//   DFPlayer RX   -> 1K resistor -> GPIO 18      DFPlayer TX -> GPIO 7
//   DFPlayer SPK1 / SPK2 -> the speaker's two pads (either way round)
//   HW-479 R -> GPIO 40, G -> GPIO 41, B -> GPIO 42, "-" (GND) -> board GND
//
// Without an SD card it still reports whether the wiring works (and the light test runs).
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

// Sends a reset to the DFPlayer by hand and prints every byte it answers, in hex.
// A healthy answer looks like: 7E FF 06 3F ... EF  (or 7E FF 06 40 ... EF when there is no card).
// Nothing at all = TX/RX or GND not connected. Random bytes = loose GND or a bad wire.
void rawRead(uint32_t ms) {
  uint32_t start = millis();
  int n = 0;
  while (millis() - start < ms) {
    if (dfSerial.available()) {
      Serial.printf("%02X ", dfSerial.read());
      n++;
    }
  }
  Serial.printf("%s(%d bytes)\n", n ? "" : "nothing ", n);
}

void rawCheck() {
  const uint8_t reset[] = {0x7E, 0xFF, 0x06, 0x0C, 0x00, 0x00, 0x00, 0xFE, 0xEF, 0xEF};
  const uint8_t query[] = {0x7E, 0xFF, 0x06, 0x3F, 0x00, 0x00, 0x00, 0xFE, 0xBC, 0xEF};   // "which storage is online?"
  while (dfSerial.available()) dfSerial.read();
  dfSerial.write(reset, sizeof(reset));
  Serial.print("After reset (5 s): ");
  rawRead(5000);                      // the DFPlayer restarts; its start-up message can take a few seconds
  dfSerial.write(query, sizeof(query));
  Serial.print("After query (1 s): ");
  rawRead(1000);
  Serial.println("Send me these two lines.");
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
    // begin() only succeeds with a card in. Its last message still tells us if the wiring works.
    uint8_t t = df.readType();
    if (t == TimeOut) {
      Serial.println("DFPlayer did NOT answer: check VCC/GND, and swap the TX/RX wires (keep the 1K on DFPlayer RX).");
    } else if (t == DFPlayerError && df.read() == Busy) {
      Serial.println("DFPlayer answers: power and TX/RX wiring are OK. No SD card found (insert one to play).");
    } else {
      Serial.printf("DFPlayer sent something unclear (message type %d). Raw check follows.\n", t);
    }
    rawCheck();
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
