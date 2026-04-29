#include <WiFi.h>

// TODO: 替换为你的 WiFi 名称和密码
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

unsigned long lastPrintMs = 0;

void scanAndPrintWifiList() {
  Serial.println("[WiFi] 开始扫描周围网络...");
  int networkCount = WiFi.scanNetworks();

  if (networkCount <= 0) {
    Serial.println("[WiFi] 未扫描到可用网络");
    return;
  }

  Serial.print("[WiFi] 扫描到网络数量: ");
  Serial.println(networkCount);

  for (int i = 0; i < networkCount; i++) {
    Serial.print("  ");
    Serial.print(i + 1);
    Serial.print(". SSID: ");
    Serial.print(WiFi.SSID(i));
    Serial.print("  RSSI: ");
    Serial.print(WiFi.RSSI(i));
    Serial.print(" dBm  加密: ");
    Serial.println(WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "开放" : "已加密");
  }

  WiFi.scanDelete();
}

void printWifiInfo() {
  wl_status_t status = WiFi.status();
  Serial.print("[WiFi] 状态: ");
  Serial.print(status);
  Serial.print("  RSSI: ");
  Serial.print(WiFi.RSSI());
  Serial.print(" dBm");

  if (status == WL_CONNECTED) {
    Serial.print("  IP: ");
    Serial.print(WiFi.localIP());
    Serial.print("  网关: ");
    Serial.print(WiFi.gatewayIP());
    Serial.print("  子网掩码: ");
    Serial.println(WiFi.subnetMask());
  } else {
    Serial.println("  未连接");
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("=== ESP32 WiFi 连接测试 ===");
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);
  delay(200);

  scanAndPrintWifiList();

  Serial.print("[WiFi] 正在连接到: ");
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
    Serial.println("[WiFi] 连接成功");
    Serial.print("[WiFi] 本机 IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("[WiFi] 连接失败，请检查 SSID/密码或路由器状态");
  }
}

void loop() {
  // 每 3 秒打印一次网络状态，便于串口监视器观察连接情况
  if (millis() - lastPrintMs >= 3000) {
    lastPrintMs = millis();
    printWifiInfo();
  }
}
