#include <ESP32Servo.h>

// 按 cat_laser_project_plan.md 接线：ESP32-C3 Super Mini 舵机信号 GPIO10
const int SERVO_PIN = 10;
Servo servo1;

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("ESP32 Servo test start (GPIO10)");

  // 标准舵机参数：50Hz，500~2400us
  servo1.setPeriodHertz(50);
  servo1.attach(SERVO_PIN, 500, 2400);
  servo1.write(90);
  delay(500);
}

void loop() {
  // 30 -> 150，避免大部分舵机在极限位抖动
  for (int angle = 30; angle <= 150; angle += 2) {
    servo1.write(angle);
    delay(20);
  }

  // 150 -> 30
  for (int angle = 150; angle >= 30; angle -= 2) {
    servo1.write(angle);
    delay(20);
  }
}
