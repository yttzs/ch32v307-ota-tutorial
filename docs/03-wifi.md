# 第三阶段 ESP8266 与巴法云 OTA

最后一轮把数据来源移到巴法云。PC3 触发后，CH32V307 在 Bootloader 里通过 USART2 控制 ESP8266。设备查询主题的最新固件链接，下载并校验包，再复位安装 APP。电脑只在编译、首次烧录或查看日志时使用。

![CH32V307 与 ESP8266 串口接线](images/wiring.svg)

PA2 是 USART2 TX，接 ESP8266 RX。PA3 是 USART2 RX，接 ESP8266 TX。两端共地并使用 3.3 V UART 电平，给 ESP8266 提供符合模块规格的电源并保持 EN/CH_PD 使能。PC3 仍是升级按键。USART1 的 PA9/PA10 保留给电脑串口日志，115200、8N1。

实测模块为 ESP8266 1 MB，Bin version 2.2.0，AT version 2.3.0.0-dev，串口 115200。该模块支持 AT 被动接收和 SSL SNI。Bootloader 优先使用被动接收，并通过 USART2 RX DMA1 Channel 6 接收数据。整包在 RAM 中通过长度与 CRC 检查后，才允许写入 Flash 暂存区。

## 操作步骤

1. 在巴法云 TCP 设备云创建用于 OTA 的主题。本项目使用普通 TCP，对应 `deviceType=3`。主题名和类型要与本地配置一致。
2. 在 `work/03-wifi/wifi_config.local.json` 配置 2.4 GHz WiFi、巴法云 UID、主题和类型。参照 [构建说明](build.md) 得到首次烧录文件和待上传的 APP 包。
3. 选择主题卡片的 **OTA**，上传 `work/03-wifi/dist/OTA_APP_V2_wifi.bin`。这个文件是 32 字节描述头加 APP BIN，包头含运行区偏移、长度、APP 版本和 CRC32。实测上传包为 23,900 字节，其中 APP 为 23,868 字节。
4. 用 WCH-Link 烧录并校验 `work/03-wifi/dist/factory_wifi_v1.hex`。PC0 常亮时按一次 PC3。下载、暂存、复位、复制和启动由设备完成。
5. PC1 常亮后，核对日志里的 `OTA_APP_STARTED V=2 CRC=...`。复位后应保持 PC1 常亮。下面命令只看日志，可先运行再按键。

```powershell
cd .\work\03-wifi
python .\OtaTools\monitor_wifi.py --port COM5 --command NONE --seconds 240 --stop-on-result
```

```mermaid
sequenceDiagram
    participant A as 旧 APP
    participant B as Bootloader
    participant E as ESP8266
    participant C as 巴法云
    A->>B: PC3 保存请求 · 复位
    B->>E: AT 联网
    E->>C: HTTPS 查询固件元数据
    C-->>E: 下载链接和文件大小
    E->>C: 请求升级包
    C-->>E: 包头和 APP BIN
    E-->>B: UART 分块回传
    B->>B: 验长验 CRC · 暂存 · 复位安装
    B->>A: 跳转至新 APP · PC1 常亮
```

设备通过 HTTPS 查询 `firmwareVersion`，实际板测使用接口返回的 HTTP 下载链接。巴法云的上传修订号与包头中的 APP 版本号分别记录。本实验用 PC3 触发查询，TCP 主题用于关联文件。平台参数见 [巴法云 OTA 接口](https://cloud.bemfa.com/docs/src/api_ota.html)，模块命令见 [乐鑫 ESP-AT 文档](https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html)。

更新文件后再次按 PC3，设备会查询最新链接。重复下载相同内容时，Bootloader 发现运行区 CRC 一致就跳过复制。PC0 在复制过程中会闪烁。若持续每约 300 ms 翻转，查看 COM5 的错误日志，当前程序可能已停在诊断循环。此时可通过串口发送 `RETRY` 重新下载，或在当前 APP 完整时发送 `RUN` 继续启动，命令末尾加回车换行。
