#include "cat_time.h"
#include <WiFi.h>
#include <time.h>

static bool s_ntp_configured = false;

static int32_t read_gmt_offset_sec() {
  int32_t off = 8 * 3600;
  if (cat_state_lock(pdMS_TO_TICKS(30))) {
    off = gCfg.gmt_offset_sec;
    cat_state_unlock();
  }
  return off;
}

void cat_time_notify_gmt_changed() { s_ntp_configured = false; }

void cat_time_poll() {
  if (WiFi.status() != WL_CONNECTED) {
    s_ntp_configured = false;
    return;
  }
  if (s_ntp_configured)
    return;
  int32_t gmt = read_gmt_offset_sec();
  configTime(gmt, 0, "ntp.aliyun.com", "pool.ntp.org", "cn.pool.ntp.org");
  s_ntp_configured = true;
  Serial.printf("[NTP] configTime offset=%ld s\n", (long)gmt);
}

bool cat_time_is_synced() {
  time_t t = time(nullptr);
  if (t < (time_t)1609459200)
    return false;
  struct tm ti;
  return getLocalTime(&ti, 0);
}

bool cat_time_get_local_tm(struct tm *out) {
  if (!out)
    return false;
  return getLocalTime(out, 0);
}

bool cat_time_schedule_gating_active(const CatConfig *cfg) {
  return cfg->schedule_enabled && cat_time_is_synced();
}

bool cat_time_auto_window_allowed(const CatConfig *cfg) {
  if (!cat_time_schedule_gating_active(cfg))
    return true;

  struct tm t;
  if (!getLocalTime(&t, 0))
    return true;

  int cur = t.tm_hour * 60 + t.tm_min;
  int s0 = (int)cfg->sch_start_h * 60 + (int)cfg->sch_start_m;
  int s1 = (int)cfg->sch_end_h * 60 + (int)cfg->sch_end_m;
  if (s0 <= s1)
    return cur >= s0 && cur <= s1;
  return cur >= s0 || cur <= s1;
}
