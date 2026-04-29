#include <Arduino.h>

const int LASER_PIN = 0;

void setup() {
  pinMode(LASER_PIN, OUTPUT);
  digitalWrite(LASER_PIN, LOW);

  Serial.begin(115200);
  delay(500);
  Serial.println("GPIO0 laser test start");
}

void loop() {
  // 1s 周期：500ms 高电平 + 500ms 低电平
  digitalWrite(LASER_PIN, HIGH);
  delay(500);

  digitalWrite(LASER_PIN, LOW);
  delay(500);
}
