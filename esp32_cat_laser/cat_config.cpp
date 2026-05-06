#include "cat_config.h"

Preferences prefsWifi;
Preferences prefsApp;
SemaphoreHandle_t gStateMutex;
CatConfig gCfg;
SensorSnapshot gSnap;
CatManual gManual = {false, 90, false, false};
RuntimeSnapshot gRun = {false, false, 90, false, false, false, false, 0};
CatSessionStats gSessionStats = {0, 0};

/** 定期写入 NVS 的间隔（断电前时长误差不超过该值） */
static const uint32_t kSessionStatsSaveIntervalMs = 30000;

void cat_config_set_defaults(CatConfig *c) {
  c->thr_imu = 2500.0f;
  c->thr_dark = 1200;
  c->thr_audio = 400;
  // 统一使用亮度语义：light_adc 越高越亮，越低越暗。
  // dark_is_low 保留用于兼容旧配置，但主逻辑固定按“亮度低于阈值=黑暗”。
  c->dark_is_low = true;
  c->imu_hold_sec = 1.0f;
  c->debounce_ms = 200;
  c->and_window_ms = 800;
  c->play_sec = 15;
  c->angle_min = 45;
  c->angle_max = 135;
  c->servo_speed_min_dps = 120;
  c->servo_speed_max_dps = 500;
  c->laser_enable = true;

  c->schedule_enabled = false;
  c->sch_start_h = 22;
  c->sch_start_m = 0;
  c->sch_end_h = 6;
  c->sch_end_m = 0;
  c->gmt_offset_sec = 8 * 3600;
}

bool cat_config_load_nvs(CatConfig *c) {
  cat_config_set_defaults(c);
  Preferences p;
  if (!p.begin(NS_CAT, false))
    return false;
  if (p.isKey("thr_imu"))
    c->thr_imu = p.getFloat("thr_imu", c->thr_imu);
  if (p.isKey("thr_dark"))
    c->thr_dark = (uint16_t)p.getUInt("thr_dark", c->thr_dark);
  if (p.isKey("thr_audio"))
    c->thr_audio = (uint16_t)p.getUInt("thr_audio", c->thr_audio);
  c->imu_hold_sec = p.getFloat("imu_hold", c->imu_hold_sec);
  c->dark_is_low = p.getBool("dark_is_low", c->dark_is_low);
  c->debounce_ms = p.getUInt("deb_ms", c->debounce_ms);
  c->and_window_ms = p.getUInt("win_ms", c->and_window_ms);
  c->play_sec = p.getUInt("play_sec", c->play_sec);
  c->angle_min = (uint16_t)p.getUInt("ang_min", c->angle_min);
  c->angle_max = (uint16_t)p.getUInt("ang_max", c->angle_max);
  c->servo_speed_min_dps =
      (uint16_t)p.getUInt("spd_min", c->servo_speed_min_dps);
  c->servo_speed_max_dps =
      (uint16_t)p.getUInt("spd_max", c->servo_speed_max_dps);
  c->laser_enable = p.getBool("laser_en", c->laser_enable);

  c->schedule_enabled = p.getBool("sch_en", c->schedule_enabled);
  c->sch_start_h = (uint8_t)constrain((int)p.getUInt("sh", c->sch_start_h), 0, 23);
  c->sch_start_m = (uint8_t)constrain((int)p.getUInt("sm", c->sch_start_m), 0, 59);
  c->sch_end_h = (uint8_t)constrain((int)p.getUInt("eh", c->sch_end_h), 0, 23);
  c->sch_end_m = (uint8_t)constrain((int)p.getUInt("em", c->sch_end_m), 0, 59);
  c->gmt_offset_sec = (int32_t)p.getInt("gmt", c->gmt_offset_sec);
  p.end();
  return true;
}

void cat_config_save_nvs(const CatConfig *c) {
  Preferences p;
  if (!p.begin(NS_CAT, false))
    return;
  p.putFloat("thr_imu", c->thr_imu);
  p.putUInt("thr_dark", c->thr_dark);
  p.putUInt("thr_audio", c->thr_audio);
  p.putFloat("imu_hold", c->imu_hold_sec);
  p.putBool("dark_is_low", c->dark_is_low);
  p.putUInt("deb_ms", c->debounce_ms);
  p.putUInt("win_ms", c->and_window_ms);
  p.putUInt("play_sec", c->play_sec);
  p.putUInt("ang_min", c->angle_min);
  p.putUInt("ang_max", c->angle_max);
  p.putUInt("spd_min", c->servo_speed_min_dps);
  p.putUInt("spd_max", c->servo_speed_max_dps);
  p.putBool("laser_en", c->laser_enable);

  p.putBool("sch_en", c->schedule_enabled);
  p.putUInt("sh", c->sch_start_h);
  p.putUInt("sm", c->sch_start_m);
  p.putUInt("eh", c->sch_end_h);
  p.putUInt("em", c->sch_end_m);
  p.putInt("gmt", (int)c->gmt_offset_sec);
  p.end();
}

void cat_config_apply_runtime(const CatConfig *c) {
  if (cat_state_lock(pdMS_TO_TICKS(50))) {
    gCfg = *c;
    cat_state_unlock();
  }
}

bool cat_state_lock(TickType_t ms) {
  return gStateMutex && xSemaphoreTake(gStateMutex, ms) == pdTRUE;
}

void cat_state_unlock() {
  if (gStateMutex)
    xSemaphoreGive(gStateMutex);
}

void cat_manual_set_from_web(bool hold, uint8_t ang, bool laser) {
  if (ang > 180)
    ang = 180;
  if (!cat_state_lock(pdMS_TO_TICKS(80)))
    return;
  gManual.test_hold = hold;
  gManual.test_servo_angle = ang;
  gManual.test_laser = laser;
  cat_state_unlock();
}

void cat_manual_request_fire() {
  if (!cat_state_lock(pdMS_TO_TICKS(80)))
    return;
  gManual.request_full_play = true;
  cat_state_unlock();
}

bool cat_manual_try_start_fire(bool idle_now) {
  bool got = false;
  if (!cat_state_lock(pdMS_TO_TICKS(40)))
    return false;
  if (gManual.request_full_play && idle_now) {
    gManual.request_full_play = false;
    got = true;
  }
  cat_state_unlock();
  return got;
}

void cat_session_stats_init(void) {
  gSessionStats.prev_session_ms = 0;
  gSessionStats.max_session_ms = 0;
  Preferences p;
  if (!p.begin(NS_RUNSTAT, true))
    return;
  gSessionStats.prev_session_ms = p.getUInt("last_u", 0);
  gSessionStats.max_session_ms = p.getUInt("max_u", 0);
  p.end();
}

void cat_session_stats_poll(void) {
  static uint32_t next_save_ms = 0;
  uint32_t now = millis();
  if (next_save_ms == 0)
    next_save_ms = now + kSessionStatsSaveIntervalMs;
  if ((int32_t)(now - next_save_ms) < 0)
    return;
  next_save_ms = now + kSessionStatsSaveIntervalMs;

  Preferences p;
  if (!p.begin(NS_RUNSTAT, false))
    return;
  p.putUInt("last_u", now);
  if (now > gSessionStats.max_session_ms) {
    gSessionStats.max_session_ms = now;
    p.putUInt("max_u", now);
  }
  p.end();
}
