/*
 * ESP32-C3 Super Mini — 多传感器逗猫激光器
 *
 * 架构（FreeRTOS 三任务，与 cat_laser_project_plan.md 一致）：
 * 1) cat_web_task（低优先级）：WebServer.handleClient()、周期性 ensureApAlwaysOn()、串口状态日志。
 * 2) cat_sensor_task（中优先级）：I2C MPU6050、KY-018 ADC、INMP441(I2S)，写入 gSnap（短临界区 + gStateMutex）。
 * 3) cat_control_task（较高优先级）：读取 gCfg/gSnap，去抖 + 与门时间窗，状态机 IDLE/PLAY，
 *    舵机 PWM（LEDC）与激光 GPIO。
 *
 * 模块：cat_config（NVS+互斥） / cat_sensors / cat_actuators / cat_web
 *
 * 开发板：Arduino-ESP32，选择 ESP32C3 Dev Module。
 */

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "cat_config.h"
#include "cat_sensors.h"
#include "cat_actuators.h"
#include "cat_web.h"

static const uint32_t kStackWeb = 8192;
static const uint32_t kStackSens = 4096;
static const uint32_t kStackCtl = 4096;

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println(F("\n=== esp32_cat_laser 启动 ==="));

  gStateMutex = xSemaphoreCreateMutex();
  if (!gStateMutex) {
    Serial.println(F("mutex 创建失败"));
    while (1)
      delay(1000);
  }

  cat_config_set_defaults(&gCfg);
  cat_config_load_nvs(&gCfg);
  cat_session_stats_init();

  cat_sensors_hw_init();
  cat_actuators_hw_init();
  cat_wifi_and_http_begin();

  BaseType_t ok1 = xTaskCreate(cat_sensor_task, "sens", kStackSens, NULL, 2, NULL);
  BaseType_t ok2 = xTaskCreate(cat_control_task, "ctl", kStackCtl, NULL, 3, NULL);
  BaseType_t ok3 = xTaskCreate(cat_web_task, "web", kStackWeb, NULL, 1, NULL);

  Serial.printf("任务: sens=%d ctl=%d web=%d\n", (int)ok1, (int)ok2, (int)ok3);
  Serial.println(F("连接热点后打开 http://<AP_IP> 配置 WiFi 与 /cat 阈值"));
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(2000));
}
