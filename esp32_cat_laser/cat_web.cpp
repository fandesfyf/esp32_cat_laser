#include "cat_web.h"
#include "cat_config.h"
#include "cat_time.h"
#include <WebServer.h>
#include <WiFi.h>
#include <cstdio>
#include <math.h>
#include <time.h>

WebServer server(80);

static void ensureApAlwaysOn() {
  if (WiFi.getMode() != WIFI_AP_STA) {
    WiFi.mode(WIFI_AP_STA);
  }
  IPAddress apip = WiFi.softAPIP();
  if (apip[0] == 0) {
    WiFi.softAP(AP_SSID, AP_PASS);
  }
}

static String htmlEscape(const String &s) {
  String o;
  o.reserve(s.length() * 2);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '&')
      o += "&amp;";
    else if (c == '<')
      o += "&lt;";
    else if (c == '>')
      o += "&gt;";
    else if (c == '"')
      o += "&quot;";
    else
      o += c;
  }
  return o;
}

static String attrEscape(const String &s) { return htmlEscape(s); }

static void sendPageHeader(String &out, const char *title,
                           const char *headExtra = nullptr) {
  out += F("<!DOCTYPE html><html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>");
  if (headExtra)
    out += headExtra;
  out += F("<title>");
  out += title;
  out += F("</title><style>body{font-family:sans-serif;max-width:560px;margin:16px auto;padding:0 12px;}");
  out += F("a.btn,button{display:inline-block;margin:6px 8px 6px 0;padding:10px 14px;background:#2563eb;color:#fff;text-decoration:none;border:none;border-radius:8px;cursor:pointer;font-size:15px;}");
  out += F("a.sec{background:#64748b;}input,select{width:100%;max-width:100%;padding:8px;margin:6px 0;box-sizing:border-box;}label{display:block;margin-top:10px;}");
  out += F(".nav{margin:16px 0;} .ok{color:#16a34a;} .err{color:#dc2626;}");
  out += F(".box{background:#f8fafc;border-radius:10px;padding:12px 14px;margin:12px 0;}");
  out += F(".wifi_tbl{width:100%;border-collapse:collapse;font-size:13px;margin-top:8px;}");
  out += F(".wifi_tbl th,.wifi_tbl td{border-bottom:1px solid #e2e8f0;padding:6px 4px;text-align:left;}");
  out += F("dl{margin:6px 0;} dt{color:#64748b;font-size:12px;} dd{margin:2px 0 8px 0;font-weight:600;}");
  out += F("input[type=range]{width:100%;max-width:100%;}</style></head><body>");
}

static void sendPageFooter(String &out) { out += F("</body></html>"); }

static void handleWifiDisconnect() {
  // 仅断开当前 STA 连接，不清除已保存 SSID/密码
  WiFi.disconnect(false, false);
  ensureApAlwaysOn();
  String body;
  sendPageHeader(body, "已断开");
  body += F("<h2>已断开当前路由器连接</h2><p><a class='btn' href='/'>返回首页</a> <a class='btn sec' href='/wifi'>重新配网</a></p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleRoot() {
  wl_status_t st = WiFi.status();
  bool staOk = (st == WL_CONNECTED);

  String body;
  sendPageHeader(body, "ESP32 逗猫器配置", "<meta http-equiv='refresh' content='8'>");

  body += F("<h2>ESP32 多传感器逗猫</h2>");
  body += F("<p style='font-size:13px;color:#64748b;'>约 8 秒自动刷新。<a href='/'>刷新</a></p>");

  body += F("<div class='box'><h3 style='margin:0 0 8px 0;font-size:16px;'>本机热点 (AP)</h3><dl>");
  body += F("<dt>热点名称</dt><dd>");
  body += htmlEscape(String(AP_SSID));
  body += F("</dd><dt>热点 IP</dt><dd>");
  body += htmlEscape(WiFi.softAPIP().toString());
  body += F("</dd><dt>已连接客户端</dt><dd>");
  body += String(WiFi.softAPgetStationNum());
  body += F("</dd></dl></div>");

  body += F("<div class='box'><h3 style='margin:0 0 8px 0;font-size:16px;'>路由器 (STA)</h3><dl>");
  body += F("<dt>连接状态</dt><dd>");
  body += staOk ? F("<span class='ok'>已连接</span>") : F("<span class='err'>未连接</span>");
  body += F("</dd>");
  if (staOk) {
    body += F("<dt>SSID</dt><dd>");
    body += htmlEscape(WiFi.SSID());
    body += F("</dd><dt>STA IP</dt><dd>");
    body += htmlEscape(WiFi.localIP().toString());
    body += F("</dd><dt>RSSI</dt><dd>");
    body += String(WiFi.RSSI());
    body += F(" dBm</dd><dt>操作</dt><dd>");
    body += F("<form method='POST' action='/wifi_disconnect' style='display:inline;'>");
    body += F("<button type='submit'>断开当前 WiFi</button></form></dd>");
  } else {
    body += F("<dt>说明</dt><dd>请用「WiFi 配网」连接路由器。</dd>");
  }
  body += F("</dl></div>");

  body += F("<div class='box'><h3 style='margin:0 0 8px 0;font-size:16px;'>本地时间 (NTP)</h3><dl>");
  if (cat_time_is_synced()) {
    struct tm ti;
    if (getLocalTime(&ti, 0)) {
      body += F("<dt>状态</dt><dd><span class='ok'>已同步</span></dd>");
      body += F("<dt>当前时间</dt><dd>");
      char buf[32];
      snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
               ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday, ti.tm_hour,
               ti.tm_min, ti.tm_sec);
      body += htmlEscape(String(buf));
      body += F("</dd>");
    } else {
      body += F("<dt>状态</dt><dd>同步中…</dd>");
    }
  } else {
    body += F("<dt>状态</dt><dd><span class='err'>未同步</span>（STA 连网后自动校时）</dd>");
  }
  body += F("</dl></div>");

  body += F("<div class='nav'>");
  body += F("<a class='btn' href='/wifi'>WiFi 配网</a>");
  body += F("<a class='btn sec' href='/live'>状态/阈值</a>");
  body += F("<a class='btn sec' href='/schedule'>生效时段</a>");
  body += F("<a class='btn sec' href='/manual'>手动测试</a>");
  body += F("<a class='btn sec' href='/api/status'>JSON 状态</a>");
  body += F("</div><p style='color:#64748b;font-size:13px;'>配置存 Flash（Preferences），断电保留。</p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleWifiGet() {
  ensureApAlwaysOn();

  prefsWifi.begin(NS_WIFI, true);
  String curSsid = prefsWifi.getString(KEY_SSID, "");
  prefsWifi.end();

  int n = WiFi.scanNetworks();
  if (n < 0)
    n = 0;
  const int maxShow = 32;
  String ssidList[maxShow];
  int rssiList[maxShow];
  int visibleCount = 0;

  for (int i = 0; i < n && visibleCount < maxShow; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0)
      continue;
    ssidList[visibleCount] = ssid;
    rssiList[visibleCount] = WiFi.RSSI(i);
    visibleCount++;
  }

  for (int i = 0; i < visibleCount - 1; i++) {
    int best = i;
    for (int j = i + 1; j < visibleCount; j++) {
      if (rssiList[j] > rssiList[best])
        best = j;
    }
    if (best != i) {
      int rssiTmp = rssiList[i];
      rssiList[i] = rssiList[best];
      rssiList[best] = rssiTmp;
      String ssidTmp = ssidList[i];
      ssidList[i] = ssidList[best];
      ssidList[best] = ssidTmp;
    }
  }

  String body;
  sendPageHeader(body, "WiFi 配网");
  body += F("<h2>选择网络并输入密码</h2>");
  body += F("<p><a href='/'>返回</a> &nbsp; <a href='/wifi'>重新扫描</a></p>");
  body += F("<form method='POST' action='/save_wifi'>");
  body += F("<label>周围 WiFi</label><select name='ssid_sel'><option value=''>— 请选择 —</option>");
  for (int i = 0; i < visibleCount; i++) {
    body += F("<option value=\"");
    body += attrEscape(ssidList[i]);
    body += F("\">");
    body += htmlEscape(ssidList[i]);
    body += F("</option>");
  }
  body += F("</select>");
  if (visibleCount == 0)
    body += F("<p class='err'>未扫描到网络，可手动填 SSID。</p>");
  if (curSsid.length() > 0) {
    body += F("<p style='font-size:13px;'>已保存 SSID：<strong>");
    body += htmlEscape(curSsid);
    body += F("</strong></p>");
  }
  body += F("<label>手动 SSID（优先于下拉）</label>");
  body += F("<input name='ssid_manual' maxlength='32' placeholder='隐藏网络时填写'>");
  body += F("<label>密码</label>");
  body += F("<input name='pass' type='password' maxlength='64' placeholder='开放网络可空' autocomplete='off'>");
  body += F("<p><button type='submit'>保存并连接</button></p></form>");
  WiFi.scanDelete();
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleSaveWifi() {
  String ssid_manual = server.hasArg("ssid_manual") ? server.arg("ssid_manual") : "";
  ssid_manual.trim();
  String ssid_sel = server.hasArg("ssid_sel") ? server.arg("ssid_sel") : "";
  ssid_sel.trim();
  String ssid;
  if (ssid_manual.length() > 0)
    ssid = ssid_manual;
  else if (ssid_sel.length() > 0)
    ssid = ssid_sel;
  else {
    String body;
    sendPageHeader(body, "错误");
    body += F("<h2>未选择网络</h2><p><a class='btn' href='/wifi'>返回</a></p>");
    sendPageFooter(body);
    server.send(400, "text/html; charset=utf-8", body);
    return;
  }
  String pass = server.hasArg("pass") ? server.arg("pass") : "";
  prefsWifi.begin(NS_WIFI, false);
  prefsWifi.putString(KEY_SSID, ssid);
  prefsWifi.putString(KEY_PASS, pass);
  prefsWifi.end();
  WiFi.disconnect(false);
  delay(100);
  ensureApAlwaysOn();
  if (ssid.length() > 0)
    WiFi.begin(ssid.c_str(), pass.c_str());
  ensureApAlwaysOn();
  String body;
  sendPageHeader(body, "已保存");
  body += F("<h2>WiFi 已写入 Flash</h2><p><a class='btn' href='/'>返回首页</a></p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleSaveCat() {
  CatConfig c;
  cat_config_set_defaults(&c);
  cat_config_load_nvs(&c);

  if (server.hasArg("thr_imu")) {
    String imuArg = server.arg("thr_imu");
    imuArg.trim();
    if (imuArg.length() > 0)
      c.thr_imu = imuArg.toFloat();
  }
  if (server.hasArg("thr_dark"))
    c.thr_dark = (uint16_t)server.arg("thr_dark").toInt();
  if (server.hasArg("thr_audio"))
    c.thr_audio = (uint16_t)server.arg("thr_audio").toInt();
  if (server.hasArg("imu_hold_sec")) {
    String holdArg = server.arg("imu_hold_sec");
    holdArg.trim();
    if (holdArg.length() > 0)
      c.imu_hold_sec = holdArg.toFloat();
  }
  c.dark_is_low = server.hasArg("dark_is_low");
  if (server.hasArg("debounce_ms"))
    c.debounce_ms = (uint32_t)server.arg("debounce_ms").toInt();
  if (server.hasArg("and_window_ms"))
    c.and_window_ms = (uint32_t)server.arg("and_window_ms").toInt();
  if (server.hasArg("play_sec"))
    c.play_sec = (uint32_t)server.arg("play_sec").toInt();
  if (server.hasArg("angle_min"))
    c.angle_min = (uint16_t)server.arg("angle_min").toInt();
  if (server.hasArg("angle_max"))
    c.angle_max = (uint16_t)server.arg("angle_max").toInt();
  if (server.hasArg("spd_min"))
    c.servo_speed_min_dps = (uint16_t)server.arg("spd_min").toInt();
  if (server.hasArg("spd_max"))
    c.servo_speed_max_dps = (uint16_t)server.arg("spd_max").toInt();
  c.laser_enable = true;

  if (!isfinite(c.thr_imu))
    c.thr_imu = 0;
  if (c.thr_imu < 0)
    c.thr_imu = 0;
  if (!isfinite(c.imu_hold_sec))
    c.imu_hold_sec = 0;
  if (c.imu_hold_sec < 0)
    c.imu_hold_sec = 0;
  if (c.imu_hold_sec > 30.0f)
    c.imu_hold_sec = 30.0f;
  if (c.thr_dark > 4095)
    c.thr_dark = 4095;
  if (c.angle_min > 180)
    c.angle_min = 180;
  if (c.angle_max > 180)
    c.angle_max = 180;
  if (c.angle_max < c.angle_min) {
    uint16_t t = c.angle_min;
    c.angle_min = c.angle_max;
    c.angle_max = t;
  }
  if (c.servo_speed_min_dps < 20)
    c.servo_speed_min_dps = 20;
  if (c.servo_speed_max_dps > 500)
    c.servo_speed_max_dps = 500;
  if (c.servo_speed_max_dps < c.servo_speed_min_dps) {
    uint16_t t = c.servo_speed_min_dps;
    c.servo_speed_min_dps = c.servo_speed_max_dps;
    c.servo_speed_max_dps = t;
  }
  if (c.play_sec < 1)
    c.play_sec = 1;
  if (c.play_sec > 300)
    c.play_sec = 300;

  cat_config_save_nvs(&c);
  cat_config_apply_runtime(&c);

  String body;
  sendPageHeader(body, "已保存");
  body += F("<h2>逗猫参数已保存</h2><p><a class='btn' href='/live'>继续编辑</a> <a class='btn sec' href='/'>首页</a></p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleScheduleGet() {
  CatConfig c;
  cat_config_set_defaults(&c);
  if (cat_state_lock(pdMS_TO_TICKS(80))) {
    c = gCfg;
    cat_state_unlock();
  } else {
    cat_config_load_nvs(&c);
  }
  String body;
  sendPageHeader(body, "自动触发时段");
  body += F("<h2>传感器自动逗猫 — 生效时间</h2>");
  body += F("<p><a href='/'>返回</a> <a class='btn sec' href='/live'>状态/阈值</a> <a class='btn sec' href='/manual'>手动</a></p>");
  body += F("<p style='font-size:13px;color:#64748b;'><strong>规则：</strong>只有<strong>已同步 NTP</strong>且<strong>勾选下方开关</strong>时，才按起止时刻限制<strong>自动</strong>触发；若未同步或关开关，自动触发<strong>始终允许</strong>（等同一直开启）。手动「立即逗猫」不受时段影响。跨午夜：开始时刻 &gt; 结束时刻 表示当晚至次日清晨。</p>");
  body += F("<form method='POST' action='/save_schedule'>");
  body += F("<label><input type='checkbox' name='schedule_enabled' value='1'");
  if (c.schedule_enabled)
    body += F(" checked");
  body += F("> 启用时段限制（须 NTP 已同步后才生效；否则自动一直开启）</label>");

  body += F("<label>开始（时）</label><input name='sh' type='number' min='0' max='23' value='");
  body += String((unsigned)c.sch_start_h);
  body += F("'><label>开始（分）</label><input name='sm' type='number' min='0' max='59' value='");
  body += String((unsigned)c.sch_start_m);
  body += F("'><label>结束（时）</label><input name='eh' type='number' min='0' max='23' value='");
  body += String((unsigned)c.sch_end_h);
  body += F("'><label>结束（分）</label><input name='em' type='number' min='0' max='59' value='");
  body += String((unsigned)c.sch_end_m);
  body += F("'>");

  float gmt_h = (float)c.gmt_offset_sec / 3600.0f;
  body += F("<label>相对 UTC 时区（小时，如中国 8）</label><input name='gmt_h' type='number' step='0.25' value='");
  body += String(gmt_h, 2);
  body += F("'>");

  body += F("<p><button type='submit'>保存时段与时区</button></p></form>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleSaveSchedule() {
  CatConfig c;
  cat_config_set_defaults(&c);
  cat_config_load_nvs(&c);

  c.schedule_enabled = server.hasArg("schedule_enabled");
  if (server.hasArg("sh"))
    c.sch_start_h = (uint8_t)constrain(server.arg("sh").toInt(), 0, 23);
  if (server.hasArg("sm"))
    c.sch_start_m = (uint8_t)constrain(server.arg("sm").toInt(), 0, 59);
  if (server.hasArg("eh"))
    c.sch_end_h = (uint8_t)constrain(server.arg("eh").toInt(), 0, 23);
  if (server.hasArg("em"))
    c.sch_end_m = (uint8_t)constrain(server.arg("em").toInt(), 0, 59);
  if (server.hasArg("gmt_h")) {
    float h = server.arg("gmt_h").toFloat();
    if (h < -12.0f)
      h = -12.0f;
    if (h > 14.0f)
      h = 14.0f;
    c.gmt_offset_sec = (int32_t)(h * 3600.0f);
  }

  cat_config_save_nvs(&c);
  cat_config_apply_runtime(&c);
  cat_time_notify_gmt_changed();
  cat_time_poll();

  String body;
  sendPageHeader(body, "已保存");
  body += F("<h2>时段与时区已保存</h2><p><a class='btn' href='/schedule'>继续编辑</a> <a class='btn sec' href='/'>首页</a></p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static CatManual readManualState() {
  CatManual m = {};
  if (cat_state_lock(pdMS_TO_TICKS(80))) {
    m = gManual;
    cat_state_unlock();
  }
  if (m.test_servo_angle > 180)
    m.test_servo_angle = 180;
  return m;
}

static void handleManualGet() {
  CatManual m = readManualState();
  String body;
  sendPageHeader(body, "手动测试");
  body += F("<h2>手动控制</h2>");
  body += F("<p><a href='/'>返回</a> <a class='btn sec' href='/live'>状态/阈值</a> <a class='btn sec' href='/schedule'>时段</a></p>");
  body += F("<div class='box'><h3>执行触发流程</h3><p style='font-size:13px;color:#64748b;'>与传感器无关，立即开始激光+舵机扫描一轮（时长为 play_sec）。</p>");
  body += F("<form method='POST' action='/manual_fire'><button type='submit'>立即逗猫</button></form></div>");

  body += F("<div class='box'><h3>测试接管</h3>");
  body += F("<p style='font-size:13px;color:#64748b;'>当前状态：<strong>");
  body += m.test_hold ? F("已接管") : F("自动模式");
  body += F("</strong></p>");
  body += F("<form method='POST' action='/manual_takeover_toggle'>");
  body += F("<button type='submit'>");
  body += m.test_hold ? F("释放接管（恢复自动）") : F("开启接管（手动控制舵机+激光）");
  body += F("</button></form>");

  body += F("<form method='POST' action='/manual_apply'>");
  body += F("<label>舵机角度 <span id='angv'>");
  body += String((unsigned)m.test_servo_angle);
  body += F("</span>°</label>");
  body += F("<input type='range' name='servo' min='0' max='180' value='");
  body += String((unsigned)m.test_servo_angle);
  body += F("' oninput=\"manualServoOnInput(this.value)\">");
  body += F("<p style='font-size:13px;color:#64748b;'>拖动滑条会高频实时下发舵机角度。</p>");
  body += F("<noscript><p><button type='submit'>设置舵机角度</button></p></noscript></form>");

  body += F("<form method='POST' action='/manual_laser_toggle'>");
  body += F("<button type='submit'>");
  body += m.test_laser ? F("激光：当前开（点击关闭）") : F("激光：当前关（点击开启）");
  body += F("</button></form>");

  body += F("<p style='font-size:13px;color:#64748b;'>提示：舵机/激光手动按钮在「已接管」状态下生效。</p>");
  body += F("<script>");
  body += F("let __lastSendTs=0;let __pendingServo=null;let __sending=false;");
  body += F("async function __sendServoNow(v){if(__sending)return;__sending=true;");
  body += F("try{await fetch('/manual_servo_set?servo='+encodeURIComponent(v),{method:'POST',cache:'no-store'});}catch(e){}");
  body += F("__lastSendTs=Date.now();__sending=false;");
  body += F("if(__pendingServo!==null){const p=__pendingServo;__pendingServo=null;__sendServoNow(p);}}");
  body += F("function manualServoOnInput(v){document.getElementById('angv').textContent=v;");
  body += F("const now=Date.now();const minGap=20;");
  body += F("if((now-__lastSendTs)>=minGap&&!__sending){__sendServoNow(v);}else{__pendingServo=v;}}");
  body += F("</script>");
  body += F("</div>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleManualApply() {
  CatManual m = readManualState();
  if (server.hasArg("servo"))
    m.test_servo_angle = (uint8_t)constrain(server.arg("servo").toInt(), 0, 180);
  cat_manual_set_from_web(m.test_hold, m.test_servo_angle, m.test_laser);
  server.sendHeader("Location", "/manual", true);
  server.send(302, "text/plain", "");
}

static void handleManualServoSet() {
  CatManual m = readManualState();
  if (server.hasArg("servo"))
    m.test_servo_angle = (uint8_t)constrain(server.arg("servo").toInt(), 0, 180);
  cat_manual_set_from_web(m.test_hold, m.test_servo_angle, m.test_laser);
  server.send(204, "text/plain", "");
}

static void handleManualTakeoverToggle() {
  CatManual m = readManualState();
  m.test_hold = !m.test_hold;
  cat_manual_set_from_web(m.test_hold, m.test_servo_angle, m.test_laser);
  server.sendHeader("Location", "/manual", true);
  server.send(302, "text/plain", "");
}

static void handleManualLaserToggle() {
  CatManual m = readManualState();
  m.test_laser = !m.test_laser;
  cat_manual_set_from_web(m.test_hold, m.test_servo_angle, m.test_laser);
  server.sendHeader("Location", "/manual", true);
  server.send(302, "text/plain", "");
}

static void handleManualFire() {
  cat_manual_request_fire();
  String body;
  sendPageHeader(body, "已触发");
  body += F("<h2>已请求立即逗猫</h2><p>返回 <a class='btn' href='/manual'>手动页</a></p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleLiveGet() {
  CatConfig c;
  cat_config_set_defaults(&c);
  if (cat_state_lock(pdMS_TO_TICKS(80))) {
    c = gCfg;
    cat_state_unlock();
  } else {
    cat_config_load_nvs(&c);
  }

  String body;
  sendPageHeader(body, "状态与阈值");
  body += F("<h2>状态与阈值</h2>");
  body += F("<p><a href='/'>返回</a> <a class='btn sec' href='/schedule'>时段</a> <a class='btn sec' href='/manual'>手动</a></p>");
  body += F("<div class='box'><label>刷新间隔（秒，默认 0.2）</label>");
  body += F("<input id='itv' type='number' min='0.05' step='0.05' value='0.2'>");
  body += F("<button onclick='applyItv()'>应用间隔</button> <button onclick='toggleRun()' id='runBtn'>暂停</button>");
  body += F("<p style='font-size:13px;color:#64748b;'>该页通过 /api/status 轮询刷新，便于阈值调试。</p></div>");

  body += F("<div class='box'><h3>阈值设置与实时状态</h3>");
  body += F("<div style='display:flex;gap:12px;align-items:flex-start;flex-wrap:wrap;'>");
  body += F("<div style='flex:1;min-width:240px;'>");
  body += F("<form method='POST' action='/save_cat'>");
  float imu_thr_view = isfinite(c.thr_imu) ? c.thr_imu : 0.0f;
  if (imu_thr_view < 0.0f)
    imu_thr_view = 0.0f;
  body += F("<label>IMU 震动阈值 thr_imu（| |a|-g |，浮点）</label>");
  body += F("<input name='thr_imu' type='number' step='0.01' min='0' value='");
  body += String(imu_thr_view, 3);
  body += F("'>");
  float imu_hold_view = isfinite(c.imu_hold_sec) ? c.imu_hold_sec : 0.0f;
  if (imu_hold_view < 0.0f)
    imu_hold_view = 0.0f;
  body += F("<label>IMU 触发保持 imu_hold_sec（秒）</label>");
  body += F("<input name='imu_hold_sec' type='number' step='0.1' min='0' max='30' value='");
  body += String(imu_hold_view, 2);
  body += F("'>");
  body += F("<label>亮度阈值 thr_dark（0~4095，低于即暗）</label>");
  body += F("<input name='thr_dark' type='number' value='");
  body += String((unsigned)c.thr_dark);
  body += F("'>");
  body += F("<label>声音阈值 thr_audio</label>");
  body += F("<input name='thr_audio' type='number' step='1' value='");
  body += String((unsigned)c.thr_audio);
  body += F("'>");
  body += F("<label>去抖 debounce_ms（ms）</label>");
  body += F("<input name='debounce_ms' type='number' value='");
  body += String((unsigned)c.debounce_ms);
  body += F("'>");
  body += F("<label>与门持续 and_window_ms（ms）</label>");
  body += F("<input name='and_window_ms' type='number' value='");
  body += String((unsigned)c.and_window_ms);
  body += F("'>");
  body += F("<label>单次动作 play_sec（秒）</label>");
  body += F("<input name='play_sec' type='number' value='");
  body += String((unsigned)c.play_sec);
  body += F("'>");
  body += F("<label>自动运动角度最小 angle_min（0~180）</label>");
  body += F("<input name='angle_min' type='number' value='");
  body += String((unsigned)c.angle_min);
  body += F("'>");
  body += F("<label>自动运动角度最大 angle_max（0~180）</label>");
  body += F("<input name='angle_max' type='number' value='");
  body += String((unsigned)c.angle_max);
  body += F("'>");
  body += F("<label>自动运动速度最小 spd_min（deg/s，20~500）</label>");
  body += F("<input name='spd_min' type='number' min='20' max='500' value='");
  body += String((unsigned)c.servo_speed_min_dps);
  body += F("'>");
  body += F("<label>自动运动速度最大 spd_max（deg/s，20~500；500≈0.12s/60°）</label>");
  body += F("<input name='spd_max' type='number' min='20' max='500' value='");
  body += String((unsigned)c.servo_speed_max_dps);
  body += F("'>");
  body += F("<p><button type='submit'>应用（立刻生效）</button></p></form>");
  body += F("</div>");

  body += F("<div style='flex:1;min-width:240px;'><dl>");
  body += F("<dt>亮度 light_adc（越低越暗）</dt><dd id='v_light'>-</dd>");
  body += F("<dt>声音 audio_level</dt><dd id='v_audio'>-</dd>");
  body += F("<dt>震动 imu_activity（| |a|-g |）</dt><dd id='v_imu'>-</dd>");
  body += F("<dt>imu_ok / dark_ok / sound_ok / tri_ok</dt><dd><span id='c_imu'>-</span> / <span id='c_dark'>-</span> / <span id='c_sound'>-</span> / <span id='c_tri'>-</span></dd>");
  body += F("<dt>play_active（动作中）</dt><dd id='s_play'>-</dd>");
  body += F("<dt>laser_on</dt><dd id='s_laser'>-</dd>");
  body += F("<dt>servo_angle</dt><dd id='s_servo'>-</dd>");
  body += F("<dt>本次运行时长</dt><dd id='s_uptime'>-</dd>");
  body += F("<dt>上次断电前运行时长（约）</dt><dd id='s_prev_sess'>-</dd>");
  body += F("<dt>历史最大单次运行时长</dt><dd id='s_max_sess'>-</dd>");
  body += F("</dl></div>");
  body += F("</div></div>");

  body += F("<script>");
  body += F("let timer=null;let running=true;let intervalMs=200;");
  body += F("function setTxt(id,v){const e=document.getElementById(id);if(e)e.textContent=v;}");
  body += F("function fmtHms(ms){let s=Math.floor((ms||0)/1000);if(s<0)s=0;const h=Math.floor(s/3600);s%=3600;const m=Math.floor(s/60);const ss=s%60;");
  body += F("const p=n=>String(n).padStart(2,'0');return p(h)+':'+p(m)+':'+p(ss);}");
  body += F("function yn(v){return v?'YES':'NO';}");
  body += F("async function tick(){try{const r=await fetch('/api/status');const j=await r.json();");
  body += F("setTxt('v_light',j.light_adc);setTxt('v_audio',j.audio_level);setTxt('v_imu',j.imu_activity);");
  body += F("setTxt('c_imu',yn(j.imu_ok));setTxt('c_dark',yn(j.dark_ok));setTxt('c_sound',yn(j.sound_ok));setTxt('c_tri',yn(j.tri_ok));");
  body += F("setTxt('s_play',yn(j.play_active));setTxt('s_laser',yn(j.laser_on));setTxt('s_servo',j.servo_angle);setTxt('s_uptime',fmtHms(j.uptime_ms));");
  body += F("setTxt('s_prev_sess',fmtHms(j.prev_session_ms));setTxt('s_max_sess',fmtHms(j.max_session_ms));");
  body += F("}catch(e){}}");
  body += F("function loop(){if(timer)clearInterval(timer);timer=setInterval(()=>{if(running)tick();},intervalMs);}");
  body += F("function applyItv(){const v=parseFloat(document.getElementById('itv').value||'0.2');intervalMs=Math.max(50,Math.floor(v*1000));loop();}");
  body += F("function toggleRun(){running=!running;document.getElementById('runBtn').textContent=running?'暂停':'继续';if(running)tick();}");
  body += F("applyItv();tick();");
  body += F("</script>");

  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleApiStatus() {
  SensorSnapshot s;
  CatConfig c;
  CatManual m = {};
  RuntimeSnapshot run = {};
  cat_config_set_defaults(&c);
  if (cat_state_lock(pdMS_TO_TICKS(100))) {
    s = gSnap;
    c = gCfg;
    m = gManual;
    run = gRun;
    cat_state_unlock();
  }
  bool sch_ok = cat_time_auto_window_allowed(&c);
  bool sch_gate = cat_time_schedule_gating_active(&c);
  bool synced = cat_time_is_synced();
  char tbuf[32] = "";
  struct tm ti;
  if (getLocalTime(&ti, 0))
    snprintf(tbuf, sizeof(tbuf), "%02d:%02d", ti.tm_hour, ti.tm_min);

  String j;
  j.reserve(640);
  j += F("{\"imu_activity\":");
  j += String(s.imu_activity, 2);
  j += F(",\"imu_present\":");
  j += s.imu_present ? F("true") : F("false");
  j += F(",\"light_adc\":");
  j += String(s.light_adc);
  j += F(",\"audio_raw\":");
  j += String(s.audio_raw);
  j += F(",\"audio_level\":");
  j += String(s.audio_level, 2);
  j += F(",\"thr_imu\":");
  j += String(c.thr_imu, 1);
  j += F(",\"imu_hold_sec\":");
  j += String(c.imu_hold_sec, 2);
  j += F(",\"thr_dark\":");
  j += String(c.thr_dark);
  j += F(",\"thr_audio\":");
  j += String(c.thr_audio);
  j += F(",\"spd_min\":");
  j += String(c.servo_speed_min_dps);
  j += F(",\"spd_max\":");
  j += String(c.servo_speed_max_dps);
  j += F(",\"laser_enable\":");
  j += c.laser_enable ? F("true") : F("false");
  j += F(",\"ntp_sync\":");
  j += synced ? F("true") : F("false");
  j += F(",\"local_hm\":\"");
  j += tbuf;
  j += F("\",\"schedule_en\":");
  j += c.schedule_enabled ? F("true") : F("false");
  j += F(",\"schedule_gating\":");
  j += sch_gate ? F("true") : F("false");
  j += F(",\"schedule_ok\":");
  j += sch_ok ? F("true") : F("false");
  j += F(",\"manual_hold\":");
  j += m.test_hold ? F("true") : F("false");
  j += F(",\"manual_servo\":");
  j += String(m.test_servo_angle);
  j += F(",\"manual_laser\":");
  j += m.test_laser ? F("true") : F("false");
  j += F(",\"play_active\":");
  j += run.play_active ? F("true") : F("false");
  j += F(",\"laser_on\":");
  j += run.laser_on ? F("true") : F("false");
  j += F(",\"servo_angle\":");
  j += String(run.servo_angle);
  j += F(",\"imu_ok\":");
  j += run.imu_ok ? F("true") : F("false");
  j += F(",\"dark_ok\":");
  j += run.dark_ok ? F("true") : F("false");
  j += F(",\"sound_ok\":");
  j += run.sound_ok ? F("true") : F("false");
  j += F(",\"tri_ok\":");
  j += run.tri_ok ? F("true") : F("false");
  j += F(",\"runtime_update_ms\":");
  j += String(run.update_ms);
  j += F(",\"uptime_ms\":");
  j += String(millis());
  j += F(",\"prev_session_ms\":");
  j += String(gSessionStats.prev_session_ms);
  j += F(",\"max_session_ms\":");
  j += String(gSessionStats.max_session_ms);
  j += F("}");
  server.send(200, "application/json; charset=utf-8", j);
}

void cat_wifi_and_http_begin() {
  prefsWifi.begin(NS_WIFI, true);
  String savedSsid = prefsWifi.getString(KEY_SSID, "");
  String savedPass = prefsWifi.getString(KEY_PASS, "");
  prefsWifi.end();

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);

  if (!WiFi.softAP(AP_SSID, AP_PASS)) {
    Serial.println(F("[AP] softAP 失败"));
  } else {
    Serial.print(F("[AP] "));
    Serial.print(AP_SSID);
    Serial.print(F(" IP "));
    Serial.println(WiFi.softAPIP());
  }
  ensureApAlwaysOn();

  if (savedSsid.length() > 0) {
    Serial.print(F("[STA] "));
    Serial.println(savedSsid);
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
  } else {
    Serial.println(F("[STA] 无已存 SSID"));
  }

  server.on("/", HTTP_GET, handleRoot);
  server.on("/wifi", HTTP_GET, handleWifiGet);
  server.on("/save_wifi", HTTP_POST, handleSaveWifi);
  server.on("/wifi_disconnect", HTTP_POST, handleWifiDisconnect);
  server.on("/save_cat", HTTP_POST, handleSaveCat);
  server.on("/schedule", HTTP_GET, handleScheduleGet);
  server.on("/save_schedule", HTTP_POST, handleSaveSchedule);
  server.on("/manual", HTTP_GET, handleManualGet);
  server.on("/manual_apply", HTTP_POST, handleManualApply);
  server.on("/manual_servo_set", HTTP_POST, handleManualServoSet);
  server.on("/manual_takeover_toggle", HTTP_POST, handleManualTakeoverToggle);
  server.on("/manual_laser_toggle", HTTP_POST, handleManualLaserToggle);
  server.on("/manual_fire", HTTP_POST, handleManualFire);
  server.on("/live", HTTP_GET, handleLiveGet);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.begin();
  Serial.print(F("[HTTP] http://"));
  Serial.println(WiFi.softAPIP());
}

void cat_web_task(void *param) {
  (void)param;
  uint32_t last = 0;
  for (;;) {
    cat_time_poll();
    server.handleClient();
    cat_session_stats_poll();
    uint32_t n = millis();
    if (n - last >= 5000) {
      last = n;
      ensureApAlwaysOn();
      Serial.print(F("[STA] "));
      Serial.print(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString()
                                                 : String(F("未连接")));
      Serial.print(F(" [AP] "));
      Serial.println(WiFi.softAPIP().toString());
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}
