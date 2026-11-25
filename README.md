# CH32V307 OTA 学习与移植实录

我从 B 站的 STM32 OTA 教程入门，先学习如何拆分 Bootloader 和 APP、从串口发送 BIN，再把流程移植到沁恒 CH32V307。移植时我分三轮做，每次只增加一种固件来源。先用内部 Flash 暂存包验证按键更新，再把来源换成电脑串口，最后换成 ESP8266 和巴法云。

| 阶段 | 新版固件从哪里来 | 实测结果 |
| --- | --- | --- |
| [01 按键更新](docs/01-button.md) | 首次烧录时预存到内部 Flash | 按 PC3 后从 PC0 切换到 PC1，复位后保持 PC1 |
| [02 串口更新](docs/02-serial.md) | Python 通过 COM5 发送 APP BIN | 收到 V2 启动报告，Flash 读回与发送文件一致 |
| [03 WiFi OTA](docs/03-wifi.md) | ESP8266 从巴法云拉取打包后的 BIN | 云端包、暂存区和运行区比对一致，复位保持新版 |
| [附录：STM32 到 CH32V307](docs/stm32-reference.md) | 早期 Keil 工程和学习记录 | 对照链接地址、BIN 导出和启动方式 |

![从 STM32 学习到 CH32V307 WiFi OTA](docs/images/learning-path.svg)

三阶段都把 Bootloader 放在独立 Flash 区域。APP 收到 PC3 的按键请求后先复位，Bootloader 获取并校验新版，再写入 APP 运行区。升级完成由新 APP 点亮 PC1。串口和 WiFi 版也会输出版本与 CRC，方便把“传输完成”和“新版启动”分开核对。

## 准备与源码

需要 CH32V307、WCH-Link、MounRiver Studio 和 Python 3。串口阶段需要 3.3 V USB 转串口模块，WiFi 阶段另需带 AT 固件的 ESP8266、2.4 GHz WiFi 和巴法云账号。按 [构建与烧录说明](docs/build.md) 从沁恒 EVT 在本地生成 MRS 工程，保留三套 OTA 源码并复用官方外设库与 RT-Thread 例程。

- `projects/` 包含三阶段的应用、Bootloader、MRS 配置与打包脚本。
- `tools/prepare_project.py` 将指定阶段与本地 EVT 组合到 `work/`。
- [实测与排查记录](docs/validation.md) 记载每阶段的证据、串口提交失败的原因和验证边界。

学习起点标注为 B 站 STM32 OTA 教程。具体视频标题、UP 主和 BV 号没有收录，文档中的流程图和接线图是按本项目重新绘制的。
