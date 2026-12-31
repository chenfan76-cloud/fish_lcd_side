# ESP32-S3 240x240 LCD 侧视水草鱼缸动画

独立新建的侧视版本项目（原俯视项目 `d:\esp32s3\projects\fish_lcd` 保持不变），采用与 `16_SPILCD` 相同的硬件引脚与 SPI2 20MHz DMA 驱动。

## 场景内容
- 上浅下深的柔和深海垂直渐变背景与顶部微动水面波纹线
- 底部起伏的沙壤底床（双层沙丘轮廓线 + 散落细沙粒）
- 5 丛共 15 株植根于沙壤中的抗锯齿线条水草，随水波行波左右摇晃
- 两条侧视抗锯齿线条小鱼（背鳍/腹鳍/胸鳍/叉尾/鳃线/圆眼）
- 一条侧视 3D 抗锯齿线条蝠鲼（双线饱满头鳍、缓慢上下扇翼、尖角小背鳍、双线渐细长鞭尾、不定时 360° 翻身）
- 从水草丛间缓缓上升并左右飘动的气泡轮廓

## 默认引脚配置（可在 `idf.py menuconfig` -> `Fish LCD Configuration` 修改）
| 信号 | 默认 GPIO | 说明 |
| --- | --- | --- |
| MOSI (SDA) | `11` | SPI 数据 |
| SCLK (SCL) | `12` | SPI 时钟 |
| CS | `48` | 片选 |
| DC (RS) | `47` | 数据/命令选择 |
| RST | `21` | 复位 |
| BL | `40` | 背光 |

## 更新日志

### v1.0.1
- **新增 SoftAP 手机网页配网与 NVS 持久化**（[wifista.c](components/WIFISTA/wifista.c)）：
  - 上电优先读取 NVS 中保存的 WiFi 名称与密码，已保存则自动连接 STA；失败多次自动回退到配网模式。
  - 未配置时自动开启无密码热点 `FISH_LCD_SETUP` 并启动 HTTP 服务 `http://192.168.4.1`，支持手机端提交 2.4GHz WiFi 信息。
- **新增开机配网二维码引导页**（[wifi_ui.c](components/WIFI_UI/wifi_ui.c)）：
  - 内置 ISO/IEC 18004 QR Code Version 2-L (25x25) 编码器，上电显示 `WIFI SETUP` 提示、`http://192.168.4.1` 二维码及热点名称，配网并联网成功后自动同步 NTP 时间并进入水族馆主画面。
- **画面细节优化**（[fish_anim.c](components/FISH_ANIM/fish_anim.c)）：
  - 加粗小丑鱼白色条纹两侧及尾鳍边缘的黑色描边。
  - 调整蝠鲼躯干绘制顺序并统一波浪相位着色，消除正常游动时身体与翼根结合处的分界线。

## 手机配网说明
1. 首次上电后，屏幕显示 `WIFI SETUP` 与二维码。
2. 手机连接热点 `FISH_LCD_SETUP`（无密码），扫码或访问 `http://192.168.4.1`。
3. 填写 2.4GHz WiFi 名称与密码并点击「保存并连接」。
4. 联网成功后自动同步北京时间并进入水族馆画面。

## 编译与烧录
```powershell
idf.py build
idf.py -p COMx flash monitor
```
