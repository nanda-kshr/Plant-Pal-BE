
#define RELAY_PIN 4

void setup() {
  Serial.begin(9600);
  pinMode(RELAY_PIN, OUTPUT);

  // Relay OFF initially
  digitalWrite(RELAY_PIN, HIGH);
}

void loop() {
  Serial.println("RELAY ON");
  digitalWrite(RELAY_PIN, LOW);
  delay(3000);

  Serial.println("RELAY OFF");
  digitalWrite(RELAY_PIN, HIGH);
  delay(3000);
}
