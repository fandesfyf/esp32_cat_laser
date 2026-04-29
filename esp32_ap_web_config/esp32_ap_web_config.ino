#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>

// ---------- SoftAP 固定参数（按你的要求） ----------
static const char *AP_SSID = "esp32aaa";
static const char *AP_PASS = "dynlableju";

// ---------- Preferences 命名空间与键 ----------
static const char *NS_WIFI = "wifi";
static const char *KEY_SSID = "ssid";
static const char *KEY_PASS = "pass";

static const char *NS_APP = "appcfg";
static const char *KEY_DEV_NAME = "devname";
static const char *KEY_EXTRA = "extra";  // 其他程序可用的长文本配置

WebServer server(80);
Preferences prefsWifi;
Preferences prefsApp;

// 设计约束：SoftAP 必须始终开启（与 STA 并存），不因连上路由器而关闭。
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

// 用于 HTML 双引号属性内的 value（option 等）
static String attrEscape(const String &s) {
  return htmlEscape(s);
}

static const char *encTypeShort(wifi_auth_mode_t t) {
  switch (t) {
  case WIFI_AUTH_OPEN:
    return "开放";
  case WIFI_AUTH_WEP:
    return "WEP";
  case WIFI_AUTH_WPA_PSK:
    return "WPA";
  case WIFI_AUTH_WPA2_PSK:
    return "WPA2";
  case WIFI_AUTH_WPA_WPA2_PSK:
    return "WPA/WPA2";
  case WIFI_AUTH_WPA2_ENTERPRISE:
    return "企业";
  case WIFI_AUTH_WPA3_PSK:
    return "WPA3";
  case WIFI_AUTH_WPA2_WPA3_PSK:
    return "WPA2/3";
  default:
    return "加密";
  }
}

static void sendPageHeader(String &out, const char *title, const char *headExtra = nullptr) {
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
  out += F("dl{margin:6px 0;} dt{color:#64748b;font-size:12px;} dd{margin:2px 0 8px 0;font-weight:600;}</style></head><body>");
}

static void sendPageFooter(String &out) {
  out += F("</body></html>");
}

static void handleRoot() {
  wl_status_t st = WiFi.status();
  bool staOk = (st == WL_CONNECTED);

  String body;
  // 首页自动刷新，便于观察连接状态与 IP 变化
  sendPageHeader(body, "ESP32 配置首页", "<meta http-equiv='refresh' content='8'>");

  body += F("<h2>ESP32 配置</h2>");
  body += F("<p style='font-size:13px;color:#64748b;'>本页约 8 秒自动刷新，也可 <a href='/'>立即刷新</a>。</p>");

  body += F("<div class='box'><h3 style='margin:0 0 8px 0;font-size:16px;'>本机热点 (AP)</h3><dl>");
  body += F("<dt>热点名称</dt><dd>");
  body += htmlEscape(String(AP_SSID));
  body += F("</dd><dt>热点 IP（配置页地址）</dt><dd>");
  body += htmlEscape(WiFi.softAPIP().toString());
  body += F("</dd><dt>已连接客户端数</dt><dd>");
  body += String(WiFi.softAPgetStationNum());
  body += F("</dd></dl></div>");

  body += F("<div class='box'><h3 style='margin:0 0 8px 0;font-size:16px;'>路由器 (STA)</h3><dl>");
  body += F("<dt>连接状态</dt><dd>");
  body += staOk ? F("<span class='ok'>已连接</span>") : F("<span class='err'>未连接</span>");
  body += F("</dd>");
  if (staOk) {
    body += F("<dt>当前 WiFi 名称 (SSID)</dt><dd>");
    body += htmlEscape(WiFi.SSID());
    body += F("</dd><dt>STA IP</dt><dd>");
    body += htmlEscape(WiFi.localIP().toString());
    body += F("</dd><dt>网关</dt><dd>");
    body += htmlEscape(WiFi.gatewayIP().toString());
    body += F("</dd><dt>信号 RSSI</dt><dd>");
    body += String(WiFi.RSSI());
    body += F(" dBm</dd>");
  } else {
    body += F("<dt>STA IP</dt><dd>—（未连接无局域网 IP）</dd>");
    body += F("<dt>说明</dt><dd>请在「WiFi 配网」中选择周围网络并输入密码。</dd>");
  }
  body += F("</dl></div>");

  body += F("<div class='nav'>");
  body += F("<a class='btn' href='/wifi'>WiFi 配网（扫描列表）</a>");
  body += F("<a class='btn sec' href='/app'>应用/其他配置</a>");
  body += F("</div><p style='color:#64748b;font-size:13px;'>配置保存在 Flash（Preferences/NVS），断电保留。</p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleWifiGet() {
  ensureApAlwaysOn();

  prefsWifi.begin(NS_WIFI, true);
  String curSsid = prefsWifi.getString(KEY_SSID, "");
  prefsWifi.end();

  // 同步扫描（打开本页会稍等片刻）；AP+STA 下可扫描周围路由器
  int n = WiFi.scanNetworks();
  if (n < 0)
    n = 0;
  const int maxShow = 32;
  String ssidList[maxShow];
  int rssiList[maxShow];
  int visibleCount = 0;

  // 只收集可见 SSID，并记录 RSSI 供排序
  for (int i = 0; i < n && visibleCount < maxShow; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0)
      continue;  // 隐藏网络不展示
    ssidList[visibleCount] = ssid;
    rssiList[visibleCount] = WiFi.RSSI(i);
    visibleCount++;
  }

  // 按 RSSI 从高到低排序（信号越强越靠前）
  for (int i = 0; i < visibleCount - 1; i++) {
    int best = i;
    for (int j = i + 1; j < visibleCount; j++) {
      if (rssiList[j] > rssiList[best]) {
        best = j;
      }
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
  body += F("<p><a href='/'>返回首页</a> &nbsp; <a href='/wifi'>重新扫描</a></p>");

  body += F("<form method='POST' action='/save_wifi'>");
  body += F("<label>周围 WiFi（下拉选择）</label>");
  body += F("<select name='ssid_sel'><option value=''>— 请选择 —</option>");
  for (int i = 0; i < visibleCount; i++) {
    String ssid = ssidList[i];
    body += F("<option value=\"");
    body += attrEscape(ssid);
    body += F("\">");
    body += htmlEscape(ssid);
    body += F("</option>");
  }
  body += F("</select>");

  if (visibleCount == 0) {
    body += F("<p class='err'>本次未扫描到网络，请靠近路由器或稍后点「重新扫描」；也可仅在下方手动填写 SSID。</p>");
  } else {
    body += F("<p style='font-size:13px;color:#64748b;'>已按信号强度排序显示（强到弱）；若你的网络是隐藏 SSID，请仅用下方手动输入。</p>");
  }

  if (curSsid.length() > 0) {
    body += F("<p style='font-size:13px;'>当前已保存的 SSID：<strong>");
    body += htmlEscape(curSsid);
    body += F("</strong>（修改请重新选择或填写）</p>");
  }

  body += F("<label>手动输入 SSID（填写则优先于下拉，用于隐藏网络等）</label>");
  body += F("<input name='ssid_manual' maxlength='32' placeholder='一般留空，仅用下拉即可'>");

  body += F("<label>密码</label>");
  body += F("<input name='pass' type='password' maxlength='64' placeholder='开放网络可留空' autocomplete='off'>");

  body += F("<p><button type='submit'>保存到 Flash 并连接</button></p></form>");
  body += F("<p class='ok'>说明：保存后 STA 连接该路由器；热点 <strong>esp32aaa</strong> 仍保持开启。</p>");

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
    body += F("<h2>未选择网络</h2><p>请从下拉列表选择 WiFi，或在「手动输入 SSID」中填写。</p>");
    body += F("<p><a class='btn' href='/wifi'>返回配网页</a></p>");
    sendPageFooter(body);
    server.send(400, "text/html; charset=utf-8", body);
    return;
  }

  String pass = server.hasArg("pass") ? server.arg("pass") : "";

  prefsWifi.begin(NS_WIFI, false);
  prefsWifi.putString(KEY_SSID, ssid);
  prefsWifi.putString(KEY_PASS, pass);
  prefsWifi.end();

  // 仅断开 STA，避免 aggressive disconnect 影响 AP；随后强制保持 AP+STA。
  WiFi.disconnect(false);
  delay(100);
  ensureApAlwaysOn();
  if (ssid.length() > 0) {
    WiFi.begin(ssid.c_str(), pass.c_str());
  }
  ensureApAlwaysOn();

  String body;
  sendPageHeader(body, "已保存");
  body += F("<h2>WiFi 已写入 Flash</h2><p><a class='btn' href='/'>返回首页</a> <a class='btn sec' href='/wifi'>继续修改 WiFi</a></p>");
  body += F("<p>若 SSID 正确，数秒后 STA 会显示已连接。</p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleAppGet() {
  prefsApp.begin(NS_APP, true);
  String dev = prefsApp.getString(KEY_DEV_NAME, "");
  String extra = prefsApp.getString(KEY_EXTRA, "");
  prefsApp.end();

  String body;
  sendPageHeader(body, "应用配置");
  body += F("<h2>其他程序用配置（ROM/Flash）</h2><p><a href='/'>返回首页</a> <a class='btn sec' href='/wifi' style='margin-left:8px'>去 WiFi 配网</a></p>");
  body += F("<form method='POST' action='/save_app'><label>设备名称 devname</label>");
  body += F("<input name='devname' maxlength='64' value='");
  body += htmlEscape(dev);
  body += F("'><label>扩展配置 extra（给其他程序读取）</label>");
  body += F("<input name='extra' maxlength='240' value='");
  body += htmlEscape(extra);
  body += F("'><p><button type='submit'>保存到 Flash</button></p></form>");
  body += F("<p style='font-size:13px;color:#64748b;'>代码中通过 Preferences 命名空间 <code>appcfg</code> 键 <code>devname</code> / <code>extra</code> 读取。</p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

static void handleSaveApp() {
  String dev = server.hasArg("devname") ? server.arg("devname") : "";
  String extra = server.hasArg("extra") ? server.arg("extra") : "";
  dev.trim();

  prefsApp.begin(NS_APP, false);
  prefsApp.putString(KEY_DEV_NAME, dev);
  prefsApp.putString(KEY_EXTRA, extra);
  prefsApp.end();

  String body;
  sendPageHeader(body, "已保存");
  body += F("<h2>应用配置已写入 Flash</h2><p><a class='btn' href='/'>返回首页</a> <a class='btn sec' href='/app'>继续编辑</a></p>");
  sendPageFooter(body);
  server.send(200, "text/html; charset=utf-8", body);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println(F("=== ESP32 热点 + Web 配网 ==="));

  // 读出已保存的 WiFi
  prefsWifi.begin(NS_WIFI, true);
  String savedSsid = prefsWifi.getString(KEY_SSID, "");
  String savedPass = prefsWifi.getString(KEY_PASS, "");
  prefsWifi.end();

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);

  bool apOk = WiFi.softAP(AP_SSID, AP_PASS);
  ensureApAlwaysOn();
  if (!apOk) {
    Serial.println(F("[AP] softAP 启动失败"));
  } else {
    Serial.print(F("[AP] SSID: "));
    Serial.print(AP_SSID);
    Serial.print(F("  IP: "));
    Serial.println(WiFi.softAPIP());
  }

  if (savedSsid.length() > 0) {
    Serial.print(F("[STA] 尝试连接: "));
    Serial.println(savedSsid);
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
  } else {
    Serial.println(F("[STA] 无已存 SSID，请通过网页配网"));
  }

  server.on("/", HTTP_GET, handleRoot);
  server.on("/wifi", HTTP_GET, handleWifiGet);
  server.on("/save_wifi", HTTP_POST, handleSaveWifi);
  server.on("/app", HTTP_GET, handleAppGet);
  server.on("/save_app", HTTP_POST, handleSaveApp);
  server.begin();

  Serial.print(F("[HTTP] 请连接热点后访问 http://"));
  Serial.println(WiFi.softAPIP());
}

void loop() {
  server.handleClient();

  static uint32_t last = 0;
  if (millis() - last >= 5000) {
    last = millis();
    ensureApAlwaysOn();
    Serial.print(F("[STA] "));
    Serial.print(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String(F("未连接")));
    Serial.print(F("  [AP] "));
    Serial.print(WiFi.softAPIP().toString());
    Serial.print(F("  mode="));
    Serial.println((int)WiFi.getMode());
  }
}
