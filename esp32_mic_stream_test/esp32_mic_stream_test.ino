#include <Arduino.h>
#include <driver/i2s.h>
#include <WiFi.h>
#include <WiFiUdp.h>

// WiFi 配置（按需修改）
const char* WIFI_SSID = "CMCC-201hdaM";
const char* WIFI_PASSWORD = "s4fg3nrd";

// 电脑端监听地址（改成你电脑在同一局域网下的 IP）
const char* UDP_TARGET_IP = "192.168.1.5";
const uint16_t UDP_TARGET_PORT = 12345;

WiFiUDP udp;

// ESP32-C3 Super Mini + INMP441 接线
static const int I2S_BCLK_PIN = 4;   // INMP441 SCK
static const int I2S_WS_PIN = 3;     // INMP441 WS
static const int I2S_DATA_PIN = 2;   // INMP441 SD

static const int SAMPLE_RATE = 16000;    // 16kHz
static const int CHUNK_SAMPLES = 512;    // 每次发送 512 个样本

static int32_t i2sRaw[CHUNK_SAMPLES];
static int16_t pcm16[CHUNK_SAMPLES];

void connectWiFi() {
  Serial.println();
  Serial.println("=== ESP32 WiFi Audio Stream ===");
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);
  delay(200);

  Serial.print("[WiFi] connecting to: ");
  Serial.println(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int retry = 0;
  while (WiFi.status() != WL_CONNECTED && retry < 40) {
    delay(500);
    Serial.print(".");
    retry++;
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("[WiFi] connected");
    Serial.print("[WiFi] SSID: ");
    Serial.println(WiFi.SSID());
    Serial.print("[WiFi] IP: ");
    Serial.println(WiFi.localIP());
    Serial.print("[UDP] target: ");
    Serial.print(UDP_TARGET_IP);
    Serial.print(":");
    Serial.println(UDP_TARGET_PORT);
  } else {
    Serial.println("[WiFi] connect failed");
  }
}

bool setupI2S() {
  i2s_config_t i2s_config = {};
  i2s_config.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
  i2s_config.sample_rate = SAMPLE_RATE;
  i2s_config.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
  i2s_config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  i2s_config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  i2s_config.intr_alloc_flags = 0;
  i2s_config.dma_buf_count = 6;
  i2s_config.dma_buf_len = 256;
  i2s_config.use_apll = false;
  i2s_config.tx_desc_auto_clear = false;
  i2s_config.fixed_mclk = 0;

  i2s_pin_config_t pin_config = {};
  pin_config.bck_io_num = I2S_BCLK_PIN;
  pin_config.ws_io_num = I2S_WS_PIN;
  pin_config.data_out_num = I2S_PIN_NO_CHANGE;
  pin_config.data_in_num = I2S_DATA_PIN;

  esp_err_t ret = i2s_driver_install(I2S_NUM_0, &i2s_config, 0, nullptr);
  if (ret != ESP_OK) return false;
  ret = i2s_set_pin(I2S_NUM_0, &pin_config);
  if (ret != ESP_OK) return false;
  ret = i2s_zero_dma_buffer(I2S_NUM_0);
  if (ret != ESP_OK) return false;

  return true;
}

void setup() {
  Serial.begin(115200);
  delay(600);

  connectWiFi();

  if (!setupI2S()) {
    Serial.println("I2S init failed");
    while (true) {
      delay(1000);
    }
  }

  Serial.println("[AUDIO] stream started: PCM16LE/16kHz/mono");
}

void loop() {
  size_t bytesRead = 0;
  esp_err_t ret = i2s_read(
    I2S_NUM_0,
    (void*)i2sRaw,
    sizeof(i2sRaw),
    &bytesRead,
    portMAX_DELAY
  );
  if (ret != ESP_OK || bytesRead == 0) {
    return;
  }

  int samples = bytesRead / sizeof(int32_t);
  for (int i = 0; i < samples; i++) {
    // INMP441 常见 24-bit 左对齐到 32-bit
    int32_t v = i2sRaw[i] >> 14;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    pcm16[i] = (int16_t)v;
  }

  if (WiFi.status() == WL_CONNECTED) {
    udp.beginPacket(UDP_TARGET_IP, UDP_TARGET_PORT);
    udp.write((const uint8_t*)pcm16, samples * sizeof(int16_t));
    udp.endPacket();
  }
}
