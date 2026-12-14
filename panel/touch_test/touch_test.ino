// Touch test for the 3.5" SPI screen (KMRTM35018-SPI / ILI9488 with XPT2046 touch pins)
//
// Tells you whether the screen has a working touch layer. Prints to the Serial Monitor (115200).
// The screen wiring stays as it is; add 5 jumpers from the screen's touch pins:
//
//   screen T_CLK  -> GPIO 38
//   screen T_CS   -> GPIO 39
//   screen T_DIN  -> GPIO 40
//   screen T_OUT  -> GPIO 41   (some boards print T_DO)
//   screen T_IRQ  -> GPIO 42
//
// Touch chip power comes from the screen's VCC/GND, which are already connected.
// When done, upload status_panel again.

const int T_CLK = 38, T_CS = 39, T_DIN = 40, T_DO = 41, T_IRQ = 42;

uint16_t readTouch(uint8_t cmd) {
  digitalWrite(T_CS, LOW);
  for (int i = 7; i >= 0; i--) {             // send the command, MSB first
    digitalWrite(T_DIN, (cmd >> i) & 1);
    delayMicroseconds(2);
    digitalWrite(T_CLK, HIGH);
    delayMicroseconds(2);
    digitalWrite(T_CLK, LOW);
  }
  digitalWrite(T_DIN, LOW);
  uint16_t v = 0;
  for (int i = 0; i < 16; i++) {             // read 16 clocks; the 12-bit result is in the top bits
    digitalWrite(T_CLK, HIGH);
    delayMicroseconds(2);
    v = (v << 1) | digitalRead(T_DO);
    digitalWrite(T_CLK, LOW);
    delayMicroseconds(2);
  }
  digitalWrite(T_CS, HIGH);
  return (v >> 3) & 0x0FFF;
}

void setup() {
  Serial.begin(115200);
  pinMode(T_CLK, OUTPUT);
  pinMode(T_CS, OUTPUT);
  pinMode(T_DIN, OUTPUT);
  pinMode(T_DO, INPUT);
  pinMode(T_IRQ, INPUT_PULLUP);
  digitalWrite(T_CS, HIGH);
  digitalWrite(T_CLK, LOW);
  delay(1500);
  Serial.println();
  Serial.println("Touch test. Press the screen firmly with a fingernail, then let go.");
  Serial.println("Touch layer present: IRQ shows PRESSED and X/Y change as you move.");
  Serial.println("No touch layer: IRQ stays 'up' and pressure stays near 0.");
}

void loop() {
  bool pressed = digitalRead(T_IRQ) == LOW;
  uint16_t z1 = readTouch(0xB1), z2 = readTouch(0xC1);
  uint16_t x = readTouch(0xD1), y = readTouch(0x91);
  int pressure = z1 + 4095 - z2;
  if (z1 == 0) pressure = 0;
  Serial.printf("IRQ %-8s  X %4u  Y %4u  pressure %4d\n", pressed ? "PRESSED" : "up", x, y, pressure);
  delay(250);
}
