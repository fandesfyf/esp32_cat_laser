#pragma once

#include <Arduino.h>
#include <time.h>
#include "cat_config.h"

void cat_time_poll();
void cat_time_notify_gmt_changed();
bool cat_time_is_synced();
bool cat_time_get_local_tm(struct tm *out);

/** 仅当「时段开关打开」且「NTP 已同步」时返回 true，此时才按起止时刻限制自动触发；否则不启用时段逻辑。 */
bool cat_time_schedule_gating_active(const CatConfig *cfg);

/** 当前是否允许传感器自动进入逗猫（未启用时段门控，或当前时间在允许窗口内）。 */
bool cat_time_auto_window_allowed(const CatConfig *cfg);
