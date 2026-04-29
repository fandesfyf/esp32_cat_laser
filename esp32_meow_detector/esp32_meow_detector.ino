#include <Arduino.h>
#include <driver/i2s.h>
#include <ESP32Feature28.h>
#include "meow_feature28_model.h"

// 辨别器：整窗 28 维特征（与 train_meow_feature28_model.py 一致）+ 数据训练的逻辑回归概率。
// 依赖 Arduino 库 ESP32Feature28（与训练脚本同一套特征提取）。

// ESP32-C3 Super Mini + INMP441（按你当前接线）
static const int I2S_BCLK_PIN = 4;   // INMP441 SCK
static const int I2S_WS_PIN = 3;     // INMP441 WS
static const int I2S_DATA_PIN = 2;   // INMP441 SD

// 分类控制
static const float DETECT_THRESHOLD = MEOW28_THRESHOLD;
static const float DETECT_MIN_THRESHOLD = 0.03f;     // 自适应阈值下限
static const float DETECT_DELTA_THRESHOLD = 0.02f;   // 相对噪声基线的最小抬升
static const unsigned long DETECT_COOLDOWN_MS = 1200;
static const unsigned long INFER_INTERVAL_MS = 200;
static const int MIC_GAIN = 8;
static const int WARMUP_FRAMES = 6;             // 启动后先校准约 1.2s
static const float WARMUP_MARGIN = 0.08f;       // 在热启动高分基础上抬高阈值

static const int I2S_READ_SAMPLES = 512;
static const int WINDOW_SAMPLES = 8000; // 500ms @ 16kHz
static const int STEP_SAMPLES = (16000 * INFER_INTERVAL_MS) / 1000; // 200ms -> 3200
static const int OVERLAP_SAMPLES = WINDOW_SAMPLES - STEP_SAMPLES;
static const int FEAT_DIM = MEOW28_DIM;
Feature28Extractor feature28(16000);

static int16_t audioBuffer[WINDOW_SAMPLES];
static int32_t i2sRawChunk[I2S_READ_SAMPLES];
static bool lastAboveThreshold = false;
static unsigned long lastDetectMs = 0;
static bool detectorArmed = false;
static int warmupCount = 0;
static float warmupMax = 0.0f;
static float effectiveThreshold = DETECT_MIN_THRESHOLD;
static float noiseMean = 0.0f;
static float noiseVar = 0.0f;

// 每秒统计打印
static unsigned long lastPrintMs = 0;
static unsigned long lastStatusMs = 0;
static int frameCount = 0;
static int detectCount = 0;
static float meowSum = 0.0f;
static float meowMax = 0.0f;
static float noiseSum = 0.0f;
static float noiseMax = 0.0f;
static float inferMsSum = 0.0f;
static float inferMsMax = 0.0f;
static int inferOverrunCount = 0;
static int filledSamples = 0;

bool initI2S() {
  i2s_config_t i2s_config = {};
  i2s_config.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
  i2s_config.sample_rate = 16000;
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

  // 丢弃一小段启动毛刺
  size_t bytesRead = 0;
  i2s_read(I2S_NUM_0, (void*)i2sRawChunk, sizeof(i2sRawChunk), &bytesRead, 20 / portTICK_PERIOD_MS);
  return true;
}

bool readSamplesToBuffer(int16_t* dst, int nSamples) {
  int written = 0;
  while (written < nSamples) {
    size_t bytesRead = 0;
    esp_err_t ret = i2s_read(
      I2S_NUM_0,
      (void*)i2sRawChunk,
      sizeof(i2sRawChunk),
      &bytesRead,
      portMAX_DELAY
    );
    if (ret != ESP_OK || bytesRead == 0) {
      return false;
    }
    int samples = bytesRead / sizeof(int32_t);
    for (int i = 0; i < samples && written < nSamples; i++) {
      int32_t v = (i2sRawChunk[i] >> 14) * MIC_GAIN;
      if (v > 32767) v = 32767;
      if (v < -32768) v = -32768;
      dst[written++] = (int16_t)v;
    }
  }
  return true;
}

float sigmoid(float x) {
  if (x > 20.0f) return 1.0f;
  if (x < -20.0f) return 0.0f;
  return 1.0f / (1.0f + expf(-x));
}

float predictMeowProb(const int16_t* x) {
  float feat[FEAT_DIM];
  feature28.reset();
  feature28.feed(x, WINDOW_SAMPLES);
  if (!feature28.compute(feat)) return 0.0f;

  float z = MEOW28_B;
  for (int i = 0; i < FEAT_DIM; i++) {
    float norm = (feat[i] - MEOW28_MEAN[i]) / MEOW28_STD[i];
    z += norm * MEOW28_W[i];
  }
  return sigmoid(z);
}

void printOneSecondSummary() {
  unsigned long now = millis();
  float dtSec = (now - lastPrintMs) / 1000.0f;
  if (dtSec <= 0.0f) dtSec = 1.0f;
  float inferHz = frameCount / dtSec;

  Serial.printf(
    "[1s] frames=%d hz=%.2f meow_avg=%.4f meow_max=%.4f noise_avg=%.4f noise_max=%.4f infer_avg=%.1fms infer_max=%.1fms overrun=%d thr=%.2f detect=%d\n",
    frameCount,
    inferHz,
    (frameCount > 0 ? meowSum / frameCount : 0.0f),
    meowMax,
    (frameCount > 0 ? noiseSum / frameCount : 0.0f),
    noiseMax,
    (frameCount > 0 ? inferMsSum / frameCount : 0.0f),
    inferMsMax,
    inferOverrunCount,
    effectiveThreshold,
    detectCount
  );
  frameCount = 0;
  detectCount = 0;
  meowSum = 0.0f;
  meowMax = 0.0f;
  noiseSum = 0.0f;
  noiseMax = 0.0f;
  inferMsSum = 0.0f;
  inferMsMax = 0.0f;
  inferOverrunCount = 0;
  lastPrintMs = now;
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("ESP32-C3 meow detector (Feature28 + trained LR)");

  if (!initI2S()) {
    Serial.println("[ERR] i2s init failed");
    while (true) delay(1000);
  }

  Serial.printf("streaming: window=%d samples(500ms), infer_interval=%lums, ref_thr=%.2f, cooldown=%lums\n",
                WINDOW_SAMPLES,
                INFER_INTERVAL_MS,
                DETECT_THRESHOLD,
                DETECT_COOLDOWN_MS);
  Serial.printf("warmup: frames=%d margin=%.2f\n", WARMUP_FRAMES, WARMUP_MARGIN);

  Serial.println("[INFO] filling first 500ms window...");
  if (!readSamplesToBuffer(audioBuffer, WINDOW_SAMPLES)) {
    Serial.println("[ERR] initial audio fill failed");
    while (true) delay(1000);
  }
  filledSamples = WINDOW_SAMPLES;
  Serial.println("[INFO] ready");
}

void loop() {
  unsigned long now = millis();

  if (filledSamples < WINDOW_SAMPLES) {
    if (now - lastStatusMs >= 1000) {
      Serial.printf("[1s] waiting buffer... have=%d need=%d\n", filledSamples, WINDOW_SAMPLES);
      lastStatusMs = now;
    }
    if (now - lastPrintMs >= 1000) {
      printOneSecondSummary();
    }
    delay(20);
    return;
  }

  unsigned long t0 = millis();
  float meowScore = predictMeowProb(audioBuffer);
  float inferCost = (float)(millis() - t0);
  float otherScore = 1.0f - meowScore;

  frameCount++;
  meowSum += meowScore;
  if (meowScore > meowMax) meowMax = meowScore;
  noiseSum += otherScore;
  if (otherScore > noiseMax) noiseMax = otherScore;
  inferMsSum += inferCost;
  if (inferCost > inferMsMax) inferMsMax = inferCost;
  if (inferCost > (float)INFER_INTERVAL_MS) inferOverrunCount++;

  if (!detectorArmed) {
    warmupCount++;
    if (meowScore > warmupMax) warmupMax = meowScore;
    if (warmupCount >= WARMUP_FRAMES) {
      noiseMean = warmupMax * 0.5f;
      noiseVar = 1e-5f;
      effectiveThreshold = noiseMean + DETECT_DELTA_THRESHOLD;
      if (effectiveThreshold < DETECT_MIN_THRESHOLD) effectiveThreshold = DETECT_MIN_THRESHOLD;
      if (effectiveThreshold > 0.95f) effectiveThreshold = 0.95f;
      detectorArmed = true;
      lastAboveThreshold = (meowScore >= effectiveThreshold);
      Serial.printf("[INFO] detector armed, threshold=%.3f (warmupMax=%.3f)\n",
                    effectiveThreshold, warmupMax);
    }
    if (now - lastStatusMs >= 1000) {
      Serial.printf("[WARMUP] %d/%d score=%.4f max=%.4f\n",
                    warmupCount, WARMUP_FRAMES, meowScore, warmupMax);
      lastStatusMs = now;
    }
  } else {
    const float alpha = 0.02f;
    float diff = meowScore - noiseMean;
    noiseMean += alpha * diff;
    noiseVar = (1.0f - alpha) * noiseVar + alpha * diff * diff;
    float noiseStd = sqrtf(noiseVar + 1e-8f);

    float dynThr = noiseMean + 3.0f * noiseStd;
    float deltaThr = noiseMean + DETECT_DELTA_THRESHOLD;
    effectiveThreshold = dynThr;
    if (effectiveThreshold < deltaThr) effectiveThreshold = deltaThr;
    if (effectiveThreshold < DETECT_MIN_THRESHOLD) effectiveThreshold = DETECT_MIN_THRESHOLD;
    if (effectiveThreshold > 0.95f) effectiveThreshold = 0.95f;

    bool above = (meowScore >= effectiveThreshold);
    if (above && !lastAboveThreshold) {
      if (now - lastDetectMs >= DETECT_COOLDOWN_MS) {
        detectCount++;
        Serial.printf("[MEOW] detected, miao=%.4f noise=%.4f thr=%.4f infer=%.1fms\n",
                      meowScore, otherScore, effectiveThreshold, inferCost);
        lastDetectMs = now;
      }
    }
    lastAboveThreshold = above;
  }

  if (now - lastPrintMs >= 1000) {
    printOneSecondSummary();
  }

  // 滑动窗口: 保留重叠部分并补充新样本
  memmove(audioBuffer, audioBuffer + STEP_SAMPLES, OVERLAP_SAMPLES * sizeof(int16_t));
  if (!readSamplesToBuffer(audioBuffer + OVERLAP_SAMPLES, STEP_SAMPLES)) {
    Serial.println("[ERR] read step samples failed");
    delay(100);
  }
}
