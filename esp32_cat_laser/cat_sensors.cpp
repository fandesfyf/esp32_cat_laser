#include "cat_sensors.h"
#include "cat_config.h"
#include <driver/i2s.h>
#include <Wire.h>

static const uint8_t kMpuAddr = 0x68;
static const i2s_port_t kI2sPort = I2S_NUM_0;

static bool mpu_write(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(kMpuAddr);
  Wire.write(reg);
  Wire.write(v);
  return Wire.endTransmission() == 0;
}

static bool mpu_read(uint8_t reg, uint8_t *buf, size_t n) {
  Wire.beginTransmission(kMpuAddr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0)
    return false;
  size_t got = Wire.requestFrom((int)kMpuAddr, (int)n);
  if (got != n)
    return false;
  for (size_t i = 0; i < n; i++)
    buf[i] = Wire.read();
  return true;
}

static bool mpu_probe() {
  uint8_t who = 0;
  if (!mpu_read(0x75, &who, 1))
    return false;
  return who == 0x68 || who == 0x70;
}

static bool mpu_read_accel(int16_t *ax, int16_t *ay, int16_t *az) {
  uint8_t b[6];
  if (!mpu_read(0x3B, b, 6))
    return false;
  *ax = (int16_t)((b[0] << 8) | b[1]);
  *ay = (int16_t)((b[2] << 8) | b[3]);
  *az = (int16_t)((b[4] << 8) | b[5]);
  return true;
}

void cat_sensors_hw_init() {
  analogReadResolution(12);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setClock(400000);

  i2s_config_t i2s_cfg = {};
  i2s_cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
  i2s_cfg.sample_rate = 16000;
  i2s_cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
  i2s_cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  i2s_cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  i2s_cfg.intr_alloc_flags = 0;
  i2s_cfg.dma_buf_count = 4;
  i2s_cfg.dma_buf_len = 128;
  i2s_cfg.use_apll = false;
  i2s_cfg.tx_desc_auto_clear = false;
  i2s_cfg.fixed_mclk = 0;

  i2s_pin_config_t pin_cfg = {};
  pin_cfg.bck_io_num = PIN_I2S_BCLK;
  pin_cfg.ws_io_num = PIN_I2S_WS;
  pin_cfg.data_out_num = I2S_PIN_NO_CHANGE;
  pin_cfg.data_in_num = PIN_I2S_DOUT;

  i2s_driver_install(kI2sPort, &i2s_cfg, 0, NULL);
  i2s_set_pin(kI2sPort, &pin_cfg);
  i2s_zero_dma_buffer(kI2sPort);

  delay(20);
  if (mpu_probe()) {
    mpu_write(0x6B, 0x00);
    mpu_write(0x1C, 0x00);
    delay(10);
  }
}

void cat_sensor_task(void *param) {
  (void)param;

  static uint32_t fail_count = 0;
  static float audio_env = 0;
  const float acc_lsb_per_g = 16384.0f;
  const float g0 = 9.80665f;

  const TickType_t period = pdMS_TO_TICKS(15);

  for (;;) {
    SensorSnapshot snap = {};
    snap.update_ms = millis();

    bool mpu_ok = mpu_probe();
    if (mpu_ok) {
      int16_t ax, ay, az;
      if (mpu_read_accel(&ax, &ay, &az)) {
        float ax_ms2 = ((float)ax / acc_lsb_per_g) * g0;
        float ay_ms2 = ((float)ay / acc_lsb_per_g) * g0;
        float az_ms2 = ((float)az / acc_lsb_per_g) * g0;
        float a_norm = sqrtf(ax_ms2 * ax_ms2 + ay_ms2 * ay_ms2 + az_ms2 * az_ms2);
        // 触发量使用 | |a| - g |，与 gy521 单测一致。
        snap.imu_activity = fabsf(a_norm - g0);
        snap.imu_present = true;
        fail_count = 0;
      } else {
        fail_count++;
        snap.imu_present = false;
      }
    } else {
      fail_count++;
      snap.imu_present = false;
    }

    // KY-018 当前接法：ADC 原始值越高越暗。
    // 换算成亮度后：值越高越亮，值越低越暗。
    int light_raw = analogRead(PIN_LIGHT_ADC);
    int brightness = 4095 - light_raw;
    if (brightness < 0)
      brightness = 0;
    if (brightness > 4095)
      brightness = 4095;
    snap.light_adc = (uint16_t)brightness;

    int32_t mic_buf[64];
    size_t bytes_read = 0;
    esp_err_t r = i2s_read(kI2sPort, mic_buf, sizeof(mic_buf), &bytes_read,
                           pdMS_TO_TICKS(2));
    if (r == ESP_OK && bytes_read >= sizeof(int32_t)) {
      size_t n = bytes_read / sizeof(int32_t);
      uint64_t sum_abs = 0;
      for (size_t i = 0; i < n; i++) {
        // INMP441 常见为 24-bit 有效位，这里右移 8 位后取绝对值。
        int32_t s24 = mic_buf[i] >> 8;
        sum_abs += (uint64_t)(s24 >= 0 ? s24 : -s24);
      }
      float mean_abs = (float)sum_abs / (float)n;
      float scaled = mean_abs / 256.0f;
      audio_env = audio_env * 0.85f + scaled * 0.15f;
      if (audio_env > 65535.0f)
        audio_env = 65535.0f;
      snap.audio_raw = (uint16_t)audio_env;
      snap.audio_level = audio_env;
    } else {
      snap.audio_raw = 0;
      snap.audio_level = audio_env;
    }

    if (cat_state_lock(period)) {
      gSnap = snap;
      cat_state_unlock();
    }

    vTaskDelay(period);
  }
}
