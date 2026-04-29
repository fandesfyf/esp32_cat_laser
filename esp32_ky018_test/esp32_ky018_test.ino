// KY-018 光敏模块测试
// 接线：KY-018 A0(S) -> GPIO2(A2), + -> 3V3, - -> GND

static const int PIN_LIGHT_ADC = 2;

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("=== KY-018 Light Sensor Test ===");
  analogReadResolution(12); // 0~4095
}

void loop() {
  int adc = analogRead(PIN_LIGHT_ADC);

  // 粗略亮暗判断阈值，后续按环境调整
  // KY-018 当前接法：数值越高越暗，数值越低越亮
  const int darkThreshold = 1200;
  bool isDark = adc > darkThreshold;

  Serial.print("ADC=");
  Serial.print(adc);
  Serial.print("  -> ");
  Serial.println(isDark ? "DARK" : "BRIGHT");

  delay(200);
}
