# ESP32-S3 桌面网络时钟信息屏

ESP32-S3 + 0.96" SSD1306 OLED（128×64，4 线 SPI，可切 I2C）桌面时钟：NTP 校时、Open-Meteo 天气、DHT11 室内温湿度、四页信息屏（主页含秒）、按键翻页、夜间熄屏与 OTA。

完整方案（接线表、架构、接口、验收）见 [docs/设计方案.md](docs/设计方案.md)。

## 快速开始

```powershell
. C:\Espressif\tools\Microsoft.v6.0.2.PowerShell_profile.ps1
cd d:\Work\10PE

# 本机环境修正（Trae 终端会注入 _IDF.PY_COMPLETE，导致 idf.py 静默退出）
[Environment]::SetEnvironmentVariable('_IDF.PY_COMPLETE',$null,'Process')
$env:PYTHON="$env:IDF_PYTHON_ENV_PATH\Scripts\python.exe"
# 组件缓存默认目录无写权限时，重定向到工程内（可选）
$env:IDF_COMPONENT_CACHE_PATH="d:\Work\10PE\.cache\components"

idf.py set-target esp32s3
idf.py menuconfig      # Desk Clock Configuration -> Wi-Fi SSID/密码（或用 NVS 写入）
idf.py build
idf.py -p COMx flash monitor
```

## 接线

默认 4 线 SPI（6 针模块，CS 在板上接地、不引出）：

| OLED | ESP32-S3 |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SCL | GPIO12（SPI SCLK） |
| SDA | GPIO11（SPI MOSI） |
| RES | GPIO8 |
| DC | GPIO9 |
| CS | 不接（`APP_DISPLAY_SPI_CS_GPIO=-1`）；7 针模块有 CS 时填引脚 |

4 针 I2C 模块：`menuconfig` → Display interface 选 I2C（SDA=GPIO8、SCL=GPIO9、0x3C）。

### DHT11 室内温湿度

3 针模块，丝印 `- OUT +`：

| DHT11 | ESP32-S3 | 说明 |
| --- | --- | --- |
| `+` | 3V3 | 只支持 3.3V；OUT 高电平≈3.3V，可直连 GPIO |
| `-` | GND | 共地 |
| `OUT` | GPIO4（默认，`menuconfig` 可改） | 单总线 DATA，空闲高电平 |

- 禁止 5V 供电后 OUT 直连 GPIO；5V 必须外加 10k/20k 分压或电平转换。
- 模块上拉约 100k，固件内部上拉约 45k，并联约 31k 属临界可用；读数不稳时外接 4.7k–10k 到 3V3。
- 杜邦线 <1m，远离 OLED SPI 走线与天线。采样周期默认 2s，可在 `menuconfig` 修改。

BOOT 键（GPIO0）短按依次切换 主页 → 天气页 → 室内页 → 系统页，长按 1.5s 回主页并刷新，按住 5s 触发 OTA（需配置 URL）。

## Web 控制台

固件内置单文件页面，提供两条通道：

- 局域网直连：浏览器打开 `http://<设备IP>/`（IP 见 OLED 系统页），页面走 `ws://<设备IP>/ws`，不依赖云服务
- 远程访问：页面通过 MQTT over WSS 连接 EMQX，设备通过 MQTT over TLS 上报；页面可托管在 GitHub Pages 等静态站点

功能：

- 实时显示 DHT11 温度/湿度（2s 刷新）与近 2 分钟趋势
- 编辑温度/湿度报警阈值，保存后写入设备 NVS
- 超限时显示横幅并播放提示音，支持静音 10 分钟
- 「连接与设置」可切换 自动 / 远程 MQTT / 局域网 WS，并填写 Broker WSS、用户名、密码与主题前缀；账号只保存在浏览器 localStorage

修改页面后重新打包并内嵌到固件：

```powershell
cd d:\Work\10PE\webui
npm install
npm run build
Copy-Item dist\index.html ..\components\app_web\web\index.html -Force
```

推送 `webui/` 改动后，`.github/workflows/pages.yml` 会自动构建并部署 GitHub Pages（仓库 Settings → Pages 需选择 GitHub Actions）。

协议、Kconfig 与限制见 [docs/设计方案.md](docs/设计方案.md) 第 11 章。

## 依赖

- ESP-IDF v6.0.2，target `esp32s3`
- `nixy4/u8g2`（组件管理器自动下载）
- `espressif/cjson`（组件管理器自动下载）
