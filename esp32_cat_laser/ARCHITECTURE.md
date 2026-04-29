# ESP32 Cat Laser 架构说明

## 1. 项目总体

本工程基于 `ESP32-C3 Super Mini`，实现三路传感器检测（MPU6050 震动 + 光敏黑暗 + 声音强度）与激光/舵机控制，并提供 AP 常开网页配置。

核心目标：
- 自动模式：满足传感器条件后触发一轮逗猫动作。
- 手动模式：网页可接管舵机/激光，并可立即触发完整逗猫流程。
- 网络与时间：支持 WiFi 配网、STA 断开、NTP 同步与时段限制。

---

## 2. 代码目录与模块职责

- `esp32_cat_laser.ino`
  - 系统入口：创建互斥锁、加载配置、初始化硬件、启动任务。

- `cat_config.h/.cpp`
  - 全局结构体定义：`CatConfig`、`SensorSnapshot`、`CatManual`。
  - NVS（Preferences）读写：`NS_CAT` 下保存阈值、动作参数、时段与时区参数。
  - 线程安全：`gStateMutex` + `cat_state_lock/unlock`。
  - 手动控制接口：`cat_manual_set_from_web`、`cat_manual_request_fire`。

- `cat_sensors.h/.cpp`
  - 传感器采集任务与硬件初始化。
  - MPU6050（I2C）读取加速度，输出 `imu_activity`。
  - 光敏 ADC 读取（KY-018 A0）。
  - INMP441 通过 I2S 读取音频，计算短时幅值包络。

- `cat_actuators.h/.cpp`
  - 舵机 PWM（LEDC）与激光 GPIO 控制。
  - 自动状态机：`IDLE` / `PLAY`。
  - 手动接管优先：`test_hold` 打开时，自动逻辑暂停，直接按手动参数输出。

- `cat_time.h/.cpp`
  - NTP 同步（`configTime`）。
  - 判断时间是否已同步。
  - 时段门控判断：只有「时段开关开启 + NTP已同步」时才按时间窗口限制自动触发。

- `cat_web.h/.cpp`
  - SoftAP + WebServer。
  - 网页路由与参数保存。
  - 周期调用 `cat_time_poll()`，确保连网后自动校时。

---

## 3. FreeRTOS 任务架构

在 `setup()` 中创建 3 个任务：

1. `cat_sensor_task`（优先级 2，栈 4096）
   - 周期约 15ms。
   - 读取 MPU6050 / 光敏 / 声音。
   - 更新共享快照 `gSnap`。

2. `cat_control_task`（优先级 3，栈 4096）
   - 周期约 25ms。
   - 读取 `gCfg` + `gSnap` + `gManual`。
   - 执行去抖、三路与门、时段校验与状态机。
   - 输出舵机角度与激光开关。

3. `cat_web_task`（优先级 1，栈 8192）
   - 处理 HTTP 请求。
   - 维持 AP 常开。
   - 连网后触发 NTP 配置。

共享变量访问都通过 `gStateMutex` 做短临界区保护。

---

## 4. 自动触发逻辑

自动模式触发条件（在控制任务中）：
- `imu_ok`：震动超过阈值并满足去抖。
- `dark_ok`：亮度满足黑暗判定并满足去抖。
- `sound_ok`：声音包络超过阈值并满足去抖。
- 三者同时为真并持续 `and_window_ms`。
- `laser_enable` 开启。
- 时段允许（`cat_time_auto_window_allowed`）。

状态机：
- `IDLE`：等待触发；舵机保持中位。
- `PLAY`：激光开启，舵机在 `angle_min ~ angle_max` 正弦往返扫描；`play_sec` 到时结束。

异常保护：
- MPU 丢失超过约 1s 时退出 `PLAY`。

---

## 5. 手动控制逻辑

`CatManual` 字段：
- `test_hold`：是否接管。
- `test_servo_angle`：手动舵机角度。
- `test_laser`：手动激光状态。
- `request_full_play`：请求立即执行一轮完整逗猫。

行为规则：
- `test_hold = true`：控制任务优先执行手动输出，自动触发逻辑暂停。
- 手动页拖动滑条会实时调用 `/manual_servo_set`，直接更新舵机目标角度。
- 激光通过按钮 `/manual_laser_toggle` 切换。
- `/manual_fire` 会在空闲态触发一轮完整自动动作流程。

---

## 6. NTP 与时段门控规则

时段功能规则：
- 只有同时满足：
  - `schedule_enabled = true`
  - NTP 已同步（`cat_time_is_synced()`）
- 才会按开始/结束时间限制自动触发。

否则（任一不满足）：
- 自动触发默认始终允许（等同“一直开启”）。

支持跨午夜：
- 若开始时间 > 结束时间，表示从当天晚间到次日早晨。

---

## 7. Web 路由总览

当前核心路由：
- `/`：主页（状态总览）
- `/wifi`、`/save_wifi`：WiFi 配网
- `/wifi_disconnect`：断开当前 STA（不清空已保存账号）
- `/cat`、`/save_cat`：传感器阈值与动作参数
- `/schedule`、`/save_schedule`：时段与时区
- `/manual`：手动控制页
- `/manual_apply`：手动角度（兼容提交）
- `/manual_servo_set`：滑条实时更新舵机角度
- `/manual_takeover_toggle`：接管开关
- `/manual_laser_toggle`：激光开关按钮
- `/manual_fire`：立即触发一轮逗猫
- `/api/status`：JSON 状态接口

---

## 8. 主要配置参数（NVS）

`NS_CAT` 命名空间包含：
- 触发相关：`thr_imu`、`thr_dark`、`thr_audio`、`dark_is_low`
- 时序相关：`debounce_ms`、`and_window_ms`、`play_sec`
- 动作相关：`angle_min`、`angle_max`、`laser_enable`
- 定时相关：`schedule_enabled`、`sch_start_h/m`、`sch_end_h/m`、`gmt_offset_sec`

---

## 9. 引脚分配（当前实现）

- `GPIO8`：I2C SDA（MPU6050）
- `GPIO9`：I2C SCL（MPU6050）
- `GPIO2`：光敏 ADC
- `GPIO4`：INMP441 BCLK/SCK
- `GPIO5`：INMP441 WS/LRCL
- `GPIO6`：INMP441 SD/DOUT
- `GPIO10`：舵机 PWM
- `GPIO7`：激光控制

---

## 10. 运行流程简述

1. 上电 -> `setup()`：加载配置、初始化硬件、启动 AP+HTTP。  
2. 三任务并行：
   - 传感器持续采样；
   - 控制任务根据规则驱动舵机/激光；
   - 网页任务负责配置与状态展示。  
3. 连接路由器后自动 NTP 校时。  
4. 用户可在网页调阈值、时段、手动接管或立即触发。
