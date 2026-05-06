#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

/* 硬件引脚：与 cat_laser_project_plan.md 一致（ESP32-C3 Super Mini） */
#define PIN_I2C_SDA 8
#define PIN_I2C_SCL 9
#define PIN_LIGHT_ADC 2
#define PIN_I2S_BCLK 4
#define PIN_I2S_WS 5
#define PIN_I2S_DOUT 6
#define PIN_SERVO 10
#define PIN_LASER 7

#define AP_SSID "esp32aaa"
#define AP_PASS "dynlableju"

#define NS_WIFI "wifi"
#define KEY_SSID "ssid"
#define KEY_PASS "pass"

#define NS_APP "appcfg"
#define KEY_DEV_NAME "devname"
#define KEY_EXTRA "extra"

#define NS_CAT "catcfg"

/** NVS 命名空间：上电运行时长统计（与 catcfg 分开，避免误删） */
#define NS_RUNSTAT "runstat"

struct CatConfig {
  float thr_imu;
  uint16_t thr_dark;
  uint16_t thr_audio;
  bool dark_is_low;
  float imu_hold_sec;
  uint32_t debounce_ms;
  uint32_t and_window_ms;
  uint32_t play_sec;
  uint16_t angle_min;
  uint16_t angle_max;
  uint16_t servo_speed_min_dps;
  uint16_t servo_speed_max_dps;
  bool laser_enable;

  bool schedule_enabled;
  uint8_t sch_start_h;
  uint8_t sch_start_m;
  uint8_t sch_end_h;
  uint8_t sch_end_m;
  int32_t gmt_offset_sec;
};

struct SensorSnapshot {
  float imu_activity;
  uint16_t light_adc;
  uint16_t audio_raw;
  float audio_level;
  bool imu_present;
  uint32_t update_ms;
};

struct CatManual {
  bool test_hold;
  uint8_t test_servo_angle;
  bool test_laser;
  bool request_full_play;
};

struct RuntimeSnapshot {
  bool play_active;
  bool laser_on;
  uint8_t servo_angle;
  bool imu_ok;
  bool dark_ok;
  bool sound_ok;
  bool tri_ok;
  uint32_t update_ms;
};

/** 从上一次 NVS 读出：上次上电周期末次写入值≈断电前运行时长；max 为本周期内可更新的历史最大单次时长 */
struct CatSessionStats {
  uint32_t prev_session_ms;
  uint32_t max_session_ms;
};

extern Preferences prefsWifi;
extern Preferences prefsApp;
extern SemaphoreHandle_t gStateMutex;
extern CatConfig gCfg;
extern SensorSnapshot gSnap;
extern CatManual gManual;
extern RuntimeSnapshot gRun;
extern CatSessionStats gSessionStats;

void cat_config_set_defaults(CatConfig *c);
bool cat_config_load_nvs(CatConfig *c);
void cat_config_save_nvs(const CatConfig *c);
void cat_config_apply_runtime(const CatConfig *c);

bool cat_state_lock(TickType_t ms);
void cat_state_unlock();

void cat_manual_set_from_web(bool hold, uint8_t ang, bool laser);
void cat_manual_request_fire();
bool cat_manual_try_start_fire(bool idle_now);

/** 启动后调用一次：从 Flash 载入「上次断电前时长」与历史最大时长 */
void cat_session_stats_init(void);
/** 在主循环/Web 任务中周期性调用：按间隔把当前运行时长写入 Flash */
void cat_session_stats_poll(void);
