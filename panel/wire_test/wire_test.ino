// Wire test: shows which of the watched pins are joined by a wire.
// Disconnect the screen first. Open Serial Monitor at 115200.
// Plug one jumper wire between two watched pins, e.g. 4 and 8; the monitor prints "4 <-> 8".
// No line printed = the wire (or one of the pins) is not making contact.

const int PINS[] = {4, 5, 6, 7, 8, 9, 10, 11, 12};
const int N = sizeof(PINS) / sizeof(PINS[0]);

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("wire test ready: join two of pins 4 5 6 7 8 9 10 11 12 with a wire");
}

void loop() {
  String found;
  for (int a = 0; a < N; a++) {
    for (int i = 0; i < N; i++) pinMode(PINS[i], INPUT_PULLDOWN);
    pinMode(PINS[a], OUTPUT);
    digitalWrite(PINS[a], HIGH);
    delayMicroseconds(200);
    for (int b = a + 1; b < N; b++) {
      if (digitalRead(PINS[b]) == HIGH) {
        // confirm with LOW too, so a floating pin can't fool us
        digitalWrite(PINS[a], LOW);
        pinMode(PINS[b], INPUT_PULLUP);
        delayMicroseconds(200);
        bool low = digitalRead(PINS[b]) == LOW;
        pinMode(PINS[b], INPUT_PULLDOWN);
        digitalWrite(PINS[a], HIGH);
        if (low) found += String(PINS[a]) + " <-> " + String(PINS[b]) + "   ";
      }
    }
    pinMode(PINS[a], INPUT_PULLDOWN);
  }
  Serial.println(found.length() ? "connected: " + found : String("nothing connected"));
  delay(700);
}
