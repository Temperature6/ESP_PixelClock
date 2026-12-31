# ESP_PixelClock

> 基于 ESP32-C3 和 MAX7219 驱动的 32×16 点阵屏幕桌面时钟
>
> WiFi 时间同步 / PCF8563T 掉电走时 / AHT20 温湿度显示 / WS2812B 彩色氛围灯 / 网页配网控制

## 硬件结构

![](./docs/diagram.png)

### 引脚分配（ESPC3-12-N4）

| 外设模块 | 接口/信号 | GPIO | 说明 |
| :--- | :--- | :--- | :--- |
| MAX7219 32×16 点阵（8 颗级联） | SCK / MOSI / CS | `GPIO2` / `GPIO3` / `GPIO7` | SPI2，支持 Z 字/蛇形排布配置 |
| WS2812B 氛围灯（12 颗） | DIN (RMT) | `GPIO19` | 6 种动态与温度联动光效 |
| AHT20-F 温湿度 / PCF8563T RTC | SDA / SCL | `GPIO4` / `GPIO5` | 共用 I2C0（地址 `0x38` / `0x51`） |
| 独立按键（低电平有效） | BTN_1 / BTN_2 / BTN_3 | `GPIO18` / `GPIO10` / `GPIO8` | 硬件 10K 上拉 + 100nF 消抖 |

## 软件功能与交互

### 按键操作
- **BTN_1（`GPIO18`）**：短按切换显示视图（时钟+温湿度 / 时钟+日期星期 / 大号时钟+秒进度条 / 温湿度详情 / 自动轮播）；长按 1.5s 切换 12/24 小时制
- **BTN_2（`GPIO10`）**：短按切换氛围灯模式（彩虹流光 / 暖色呼吸 / 温度联动 / 极光流动 / 静谧青色 / 关闭）；长按 1.5s 调节氛围灯亮度
- **BTN_3（`GPIO8`）**：短按循环调节屏幕亮度（0 / 2 / 5 / 9 / 15）；长按 1.5s 开启/关闭 SoftAP 网页配网热点

### WiFi 配网与校时
- 首次开机（未配置 WiFi）或长按 **BTN_3** 将广播开放热点 **`ESP_PixelClock`**，连接后浏览器访问 **`http://192.168.4.1`** 即可配置 WiFi、切换视图与光效、调节亮度及触发 NTP 校时。
- 连网后自动通过多路 NTP 服务器（阿里云 / 腾讯云 / `pool.ntp.org`）同步时间，并自动回写片外 **PCF8563T RTC**，断网重启后仍可立即恢复准确时间。
- 也可通过 `idf.py menuconfig` → `Pixel Clock Configuration` 预设默认 WiFi、时区与 NTP 服务器。

## 编译与烧录（ESP-IDF v6.0+）

```bash
idf.py set-target esp32c3
idf.py build
idf.py -p COMx flash monitor
```

> 如实际 PCB 上 8 块 8×8 点阵的物理级联走线顺序或旋转方向不同，只需修改 `main/hardware_cfg.h` 中的 `PIXEL_SCREEN_LAYOUT` 与 `PIXEL_MODULE_ROTATION_DEG` 即可。

## TODO

### 硬件可行性验证

- [x] 8×8 点阵
- [x] WS2812
- [x] PCF8563T（已完成 I2C 驱动与时间双向同步代码，待上板联调）
- [x] AHT20

### 软件功能

- [x] 基本时间显示（多视图 + 32×16 帧缓冲与字库）
- [x] WiFi 配网 / Web 控制台与 NTP 自动校时
- [x] 温湿度实时显示与定时采样
- [x] WS2812 彩色氛围灯多模式与温度联动
- [x] 按键交互与 NVS 配置持久化
