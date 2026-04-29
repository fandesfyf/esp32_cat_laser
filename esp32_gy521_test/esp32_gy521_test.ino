#include <Wire.h>
#include <math.h>

// ESP32-C3 Super Mini
static const int PIN_SDA = 8;
static const int PIN_SCL = 9;
static const uint8_t MPU_ADDR = 0x68; // GY-521 AD0 接 GND

// 参考官方《MPU-6000/MPU-6050 Register Map and Descriptions》：
// AFS_SEL=0 (±2g) -> 16384 LSB/g
// FS_SEL=0  (±250 dps) -> 131 LSB/(deg/s)
static const float ACC_LSB_PER_G = 16384.0f;
static const float GYRO_LSB_PER_DPS = 131.0f;
static const float G0 = 9.80665f;               // m/s^2
static const float DEG2RAD = 0.01745329251994f; // pi/180

static bool readBytes(uint8_t reg, uint8_t *buf, size_t n) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }
  size_t got = Wire.requestFrom((int)MPU_ADDR, (int)n);
  if (got != n) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    buf[i] = Wire.read();
  }
  return true;
}

static bool writeByte(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("=== GY-521 MPU6050 I2C Test ===");

  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);

  uint8_t who = 0;
  if (!readBytes(0x75, &who, 1)) {
    Serial.println("[ERR] WHO_AM_I 读取失败，请检查接线/SDA/SCL/供电");
    return;
  }
  Serial.print("WHO_AM_I = 0x");
  Serial.println(who, HEX);

  if (who != 0x68 && who != 0x70) {
    Serial.println("[ERR] 非预期芯片ID，请确认是 MPU6050");
    return;
  }

  // 解除休眠，设置默认量程
  writeByte(0x6B, 0x00);
  writeByte(0x1C, 0x00); // accel +-2g
  writeByte(0x1B, 0x00); // gyro +-250dps
  delay(50);

  Serial.println("[OK] MPU6050 初始化完成");
  Serial.println("[RUN] 不做静止标定，使用 |a|-g 方式去重力");
}

void loop() {
  uint8_t b[14];
  if (!readBytes(0x3B, b, sizeof(b))) {
    Serial.println("[ERR] 读取数据失败");
    delay(500);
    return;
  }

  int16_t ax = (int16_t)((b[0] << 8) | b[1]);
  int16_t ay = (int16_t)((b[2] << 8) | b[3]);
  int16_t az = (int16_t)((b[4] << 8) | b[5]);
  int16_t gx = (int16_t)((b[8] << 8) | b[9]);
  int16_t gy = (int16_t)((b[10] << 8) | b[11]);
  int16_t gz = (int16_t)((b[12] << 8) | b[13]);

  float ax_ms2 = ((float)ax / ACC_LSB_PER_G) * G0;
  float ay_ms2 = ((float)ay / ACC_LSB_PER_G) * G0;
  float az_ms2 = ((float)az / ACC_LSB_PER_G) * G0;

  float gx_rad = ((float)gx / GYRO_LSB_PER_DPS) * DEG2RAD;
  float gy_rad = ((float)gy / GYRO_LSB_PER_DPS) * DEG2RAD;
  float gz_rad = ((float)gz / GYRO_LSB_PER_DPS) * DEG2RAD;

  float acc_norm = sqrtf(ax_ms2 * ax_ms2 + ay_ms2 * ay_ms2 + az_ms2 * az_ms2);
  float lin_norm = acc_norm - G0;

  Serial.print("ACC_RAW[");
  Serial.print(ax);
  Serial.print(", ");
  Serial.print(ay);
  Serial.print(", ");
  Serial.print(az);
  Serial.print("]  GYRO_RAW[");
  Serial.print(gx);
  Serial.print(", ");
  Serial.print(gy);
  Serial.print(", ");
  Serial.print(gz);
  Serial.print("]  ACC_SI[m/s^2][");
  Serial.print(ax_ms2, 3);
  Serial.print(", ");
  Serial.print(ay_ms2, 3);
  Serial.print(", ");
  Serial.print(az_ms2, 3);
  Serial.print("]  |a|-g=");
  Serial.print(lin_norm, 3);
  Serial.print("  GYRO_SI[rad/s][");
  Serial.print(gx_rad, 4);
  Serial.print(", ");
  Serial.print(gy_rad, 4);
  Serial.print(", ");
  Serial.print(gz_rad, 4);
  Serial.println("]");

  delay(200);
}
