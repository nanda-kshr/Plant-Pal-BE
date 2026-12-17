#define RELAY_PIN 23

void relayOn()  { pinMode(RELAY_PIN, OUTPUT); digitalWrite(RELAY_PIN, LOW); }
void relayOff() { pinMode(RELAY_PIN, INPUT); }

void setup() {
  relayOff();
}

void loop() {
  relayOn();    // relay clicks on, pump runs
  delay(5000);
  relayOff();   // relay clicks off, pump stops
  delay(5000);
}