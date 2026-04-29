#include "cat_actuators.h"
#include "cat_config.h"
#include "cat_time.h"
#include <cmath>
#include <esp_arduino_version.h>

#ifndef PI
#define PI 3.14159265358979323846
#endif

#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
#define CAT_LEDC_V3 1
#else
#define CAT_LEDC_V3 0
#endif

static const int kServoFreqHz = 50;
static const int kServoResBits = 14;
// 0.12s/60deg => 500deg/s
static const uint16_t kServoSpeedFastestDegPerSec = 500;
static const uint16_t kServoSpeedMinLimitDegPerSec = 20;

static void servo_ledc_write_duty(uint32_t duty) {
#if CAT_LEDC_V3
  ledcWrite(PIN_SERVO, duty);
#else
  ledcWrite(0, duty);
#endif
}

static void servo_write_angle(uint8_t ang) {
  if (ang > 180)
    ang = 180;
  const int us_min = 500;
  const int us_max = 2500;
  int pulse_us = us_min + (int)((long)(us_max - us_min) * ang / 180);
  uint32_t max_duty = (1U << kServoResBits) - 1;
  uint32_t duty = (uint32_t)((uint64_t)pulse_us * max_duty / 20000U);
  servo_ledc_write_duty(duty);
}

void cat_actuators_hw_init() {
  pinMode(PIN_LASER, OUTPUT);
  digitalWrite(PIN_LASER, LOW);

#if CAT_LEDC_V3
  ledcAttach(PIN_SERVO, (double)kServoFreqHz, kServoResBits);
#else
  ledcSetup(0, kServoFreqHz, kServoResBits);
  ledcAttachPin(PIN_SERVO, 0);
#endif
  servo_write_angle(90);
  randomSeed((uint32_t)micros());
}

void cat_control_task(void *param) {
  (void)param;

  enum { ST_IDLE = 0, ST_PLAY = 1 };
  int state = ST_IDLE;
  uint32_t play_start_ms = 0;
  uint32_t lost_imu_since = 0;

  uint32_t deb_imu_since = 0, deb_dark_since = 0, deb_snd_since = 0;
  uint32_t tri_since = 0;
  uint32_t imu_last_over_ms = 0;
  float servo_pos = 90.0f;
  float servo_target = 90.0f;
  float servo_speed_dps = 200.0f;
  uint32_t motion_last_ms = 0;
  bool play_motion_inited = false;

  const TickType_t tick = pdMS_TO_TICKS(10);

  for (;;) {
    SensorSnapshot snap = {};
    CatConfig cfg = {};
    CatManual man = {};
    if (cat_state_lock(pdMS_TO_TICKS(40))) {
      snap = gSnap;
      cfg = gCfg;
      man = gManual;
      cat_state_unlock();
    }

    uint32_t now = millis();

    bool laser_out = false;
    uint8_t servo_out = 90;

    if (man.test_hold) {
      if (state == ST_PLAY) {
        state = ST_IDLE;
        tri_since = 0;
        deb_imu_since = deb_dark_since = deb_snd_since = 0;
      }
      servo_out = man.test_servo_angle;
      laser_out = man.test_laser;
      servo_write_angle(servo_out);
      digitalWrite(PIN_LASER, laser_out ? HIGH : LOW);

      if (cat_state_lock(pdMS_TO_TICKS(5))) {
        gRun.play_active = false;
        gRun.laser_on = laser_out;
        gRun.servo_angle = servo_out;
        gRun.imu_ok = false;
        gRun.dark_ok = false;
        gRun.sound_ok = false;
        gRun.tri_ok = false;
        gRun.update_ms = millis();
        cat_state_unlock();
      }
      vTaskDelay(tick);
      continue;
    }

    // 这里的 light_adc 是“亮度值”（0~4095，越大越亮）。
    // 黑暗判定：亮度低于阈值。
    bool dark_raw = (snap.light_adc < cfg.thr_dark);
    bool imu_over = snap.imu_present && (snap.imu_activity > cfg.thr_imu);
    if (imu_over) {
      imu_last_over_ms = now;
    }
    uint32_t imu_hold_ms = 0;
    if (cfg.imu_hold_sec > 0.0f) {
      float msf = cfg.imu_hold_sec * 1000.0f;
      if (msf > 4294000000.0f)
        msf = 4294000000.0f;
      imu_hold_ms = (uint32_t)msf;
    }
    bool imu_raw = imu_over;
    if (!imu_raw && imu_hold_ms > 0) {
      imu_raw =
          (imu_last_over_ms != 0) && ((now - imu_last_over_ms) <= imu_hold_ms);
    }
    bool snd_raw = snap.audio_level > (float)cfg.thr_audio;

    auto debounce = [&](bool raw, uint32_t &since) -> bool {
      if (raw) {
        if (since == 0)
          since = now;
        return (now - since) >= cfg.debounce_ms;
      }
      since = 0;
      return false;
    };

    bool imu_ok = debounce(imu_raw, deb_imu_since);
    bool dark_ok = debounce(dark_raw, deb_dark_since);
    bool sound_ok = debounce(snd_raw, deb_snd_since);
    bool tri = imu_ok && dark_ok && sound_ok;

    if (tri) {
      if (tri_since == 0)
        tri_since = now;
    } else {
      tri_since = 0;
    }
    bool tri_stable =
        tri_since != 0 && (now - tri_since) >= cfg.and_window_ms;

    bool schedule_ok = cat_time_auto_window_allowed(&cfg);

    if (state == ST_IDLE) {
      bool started = false;
      if (cat_manual_try_start_fire(true) && cfg.laser_enable) {
        state = ST_PLAY;
        play_start_ms = now;
        lost_imu_since = 0;
        play_motion_inited = false;
        started = true;
      }
      if (!started && tri_stable && cfg.laser_enable && schedule_ok) {
        state = ST_PLAY;
        play_start_ms = now;
        lost_imu_since = 0;
        play_motion_inited = false;
        started = true;
      }
      if (!started) {
        laser_out = false;
        uint8_t mid =
            (uint8_t)((cfg.angle_min + cfg.angle_max) / 2);
        if (mid > 180)
          mid = 90;
        servo_out = mid;
        digitalWrite(PIN_LASER, LOW);
        servo_write_angle(servo_out);
      }
    } else {
      if (!cfg.laser_enable) {
        state = ST_IDLE;
        laser_out = false;
        digitalWrite(PIN_LASER, LOW);
      } else if (!snap.imu_present) {
        if (lost_imu_since == 0)
          lost_imu_since = now;
        if (now - lost_imu_since > 1000) {
          state = ST_IDLE;
          laser_out = false;
          digitalWrite(PIN_LASER, LOW);
          lost_imu_since = 0;
          tri_since = 0;
        }
      } else {
        lost_imu_since = 0;
        uint32_t elapsed = now - play_start_ms;
        if (elapsed >= cfg.play_sec * 1000UL) {
          state = ST_IDLE;
          laser_out = false;
          digitalWrite(PIN_LASER, LOW);
          tri_since = 0;
          deb_imu_since = deb_dark_since = deb_snd_since = 0;
          play_motion_inited = false;
        } else {
          laser_out = true;
          digitalWrite(PIN_LASER, HIGH);

          uint16_t amin = cfg.angle_min;
          uint16_t amax = cfg.angle_max;
          uint16_t spd_min = cfg.servo_speed_min_dps;
          uint16_t spd_max = cfg.servo_speed_max_dps;
          if (amax < amin) {
            uint16_t t = amin;
            amin = amax;
            amax = t;
          }
          if (spd_min < kServoSpeedMinLimitDegPerSec)
            spd_min = kServoSpeedMinLimitDegPerSec;
          if (spd_max > kServoSpeedFastestDegPerSec)
            spd_max = kServoSpeedFastestDegPerSec;
          if (spd_max < spd_min) {
            uint16_t t = spd_min;
            spd_min = spd_max;
            spd_max = t;
          }
          if (amax > 180)
            amax = 180;
          if (amin > 180)
            amin = 180;

          if (!play_motion_inited) {
            uint8_t mid = (uint8_t)((amin + amax) / 2);
            servo_pos = (float)mid;
            servo_target = (float)random((long)amin, (long)amax + 1L);
            long sp = random((long)spd_min, (long)spd_max + 1L);
            servo_speed_dps = (float)sp;
            motion_last_ms = now;
            play_motion_inited = true;
          }

          float dt_s = (now - motion_last_ms) / 1000.0f;
          motion_last_ms = now;
          float step = servo_speed_dps * dt_s;
          float err = servo_target - servo_pos;
          if (fabsf(err) <= step) {
            servo_pos = servo_target;
            servo_target = (float)random((long)amin, (long)amax + 1L);
            long sp = random((long)spd_min, (long)spd_max + 1L);
            servo_speed_dps = (float)sp;
          } else {
            servo_pos += (err > 0.0f) ? step : -step;
          }

          if (servo_pos < 0.0f)
            servo_pos = 0.0f;
          if (servo_pos > 180.0f)
            servo_pos = 180.0f;
          servo_out = (uint8_t)(servo_pos + 0.5f);
          servo_write_angle(servo_out);
        }
      }
    }

    if (cat_state_lock(pdMS_TO_TICKS(5))) {
      gRun.play_active = (state == ST_PLAY);
      gRun.laser_on = laser_out;
      gRun.servo_angle = servo_out;
      gRun.imu_ok = imu_ok;
      gRun.dark_ok = dark_ok;
      gRun.sound_ok = sound_ok;
      gRun.tri_ok = tri_stable;
      gRun.update_ms = millis();
      cat_state_unlock();
    }

    vTaskDelay(tick);
  }
}
