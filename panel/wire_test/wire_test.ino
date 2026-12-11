// Wire test: shows which of the watched pins are joined by a wire, and which are wired to 3V3 or GND.
// Disconnect the screen first. Open Serial Monitor at 115200.
//   Wire between two watched pins (e.g. 4 and 8)  -> "4 <-> 8"
//   Wire from 3V3 to a watched pin (e.g. 4)        -> "4 = 3V3"
//   Wire from GND to a watched pin (e.g. 4)        -> "4 = GND"
// Nothing printed for your wire = the wire or a pin is not making contact.
// Safe: a pin found on 3V3 or GND is never driven, so nothing can short.

const int PINS[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
const int N = sizeof(PINS) / sizeof(PINS[0]);

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("wire test ready: pins 4 5 6 7 8 9 10 11 12 13, plus 3V3 / GND detection");
}

void loop() {
  String found;
  bool power[N];

  // 1) power check without driving anything
  for (int i = 0; i < N; i++) pinMode(PINS[i], INPUT_PULLDOWN);
  delayMicroseconds(300);
  bool high[N];
  for (int i = 0; i < N; i++) high[i] = digitalRead(PINS[i]) == HIGH;
  for (int i = 0; i < N; i++) pinMode(PINS[i], INPUT_PULLUP);
  delayMicroseconds(300);
  for (int i = 0; i < N; i++) {
    bool low = digitalRead(PINS[i]) == LOW;
    power[i] = high[i] || low;
    if (high[i]) found += String(PINS[i]) + " = 3V3   ";
    else if (low) found += String(PINS[i]) + " = GND   ";
  }

  // 2) pin-to-pin check, skipping pins tied to power
  for (int a = 0; a < N; a++) {
    if (power[a]) continue;
    for (int i = 0; i < N; i++) pinMode(PINS[i], INPUT_PULLDOWN);
    pinMode(PINS[a], OUTPUT);
    digitalWrite(PINS[a], HIGH);
    delayMicroseconds(200);
    for (int b = a + 1; b < N; b++) {
      if (power[b] || digitalRead(PINS[b]) != HIGH) continue;
      digitalWrite(PINS[a], LOW);
      pinMode(PINS[b], INPUT_PULLUP);
      delayMicroseconds(200);
      bool low = digitalRead(PINS[b]) == LOW;
      pinMode(PINS[b], INPUT_PULLDOWN);
      digitalWrite(PINS[a], HIGH);
      if (low) found += String(PINS[a]) + " <-> " + String(PINS[b]) + "   ";
    }
    pinMode(PINS[a], INPUT_PULLDOWN);
  }
  for (int i = 0; i < N; i++) pinMode(PINS[i], INPUT);

  Serial.println(found.length() ? "connected: " + found : String("nothing connected"));
  delay(700);
}
