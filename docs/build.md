# 构建与烧录

从 [沁恒 CH32V307 SDK](https://github.com/openwch/ch32v307) 或 [沁恒 EVT 下载页](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 获取含 `RT-Thread/rt-thread` 和 `IAP/USB_UART/CHV30x_APP` 的 EVT。项目使用这两个例程及 `EVT/EXAM/SRC` 中的外设库与启动文件。第三方代码从各自来源获取，保留原版权和许可标记。

在仓库根目录运行下列命令。将示例路径替换成实际 EVT 和 MRS 中包含 `riscv-none-embed-gcc.exe` 的目录。

```powershell
$evt = 'D:\SDK\CH32V307EVT\EVT\EXAM'
$gcc = 'D:\MounRiver_Studio2\resources\app\resources\win32\components\WCH\Toolchain\RISC-V Embedded GCC\bin'
python .\tools\prepare_project.py button --evt $evt
python .\tools\prepare_project.py serial --evt $evt
python .\tools\prepare_project.py wifi --evt $evt

.\work\01-button\build.ps1 -Toolchain $gcc
.\work\02-serial\build.ps1 -Toolchain $gcc
.\work\03-wifi\build.ps1 -Toolchain $gcc
```

首次构建 WiFi 版可以验证编译。板测前先在 `work/03-wifi/wifi_config.local.json` 填入自己的网络和主题配置，重新构建。生成配置和完整 WiFi 固件含本地网络信息，留在 Git 忽略的 `work/`。巴法云只上传打包后的 APP。

在 MRS 可打开相应的 `ButtonIAP.wvproj`、`SerialIAP.wvproj`、`WifiIAP.wvproj`。两种构建配置 `obj` 和 `obj_v2` 分别生成 APP V1、V2 的 ELF 与 BIN，Bootloader 有独立 `.wvproj`。首次烧录需要对应的完整 factory HEX，WCH-Link 烧录后校验。使用同名 BIN 烧录时设起始地址为 `0x08000000`。APP 独立 BIN 按运行区链接，用于生成升级包。

| 阶段 | 生成目录 | 首次烧录文件 |
| --- | --- | --- |
| 按键 | `work/01-button/dist` | `factory_v1_with_v2.hex` |
| 串口 | `work/02-serial/dist` | `factory_serial_v1.hex` |
| WiFi | `work/03-wifi/dist` | `factory_wifi_v1.hex` |

在 MRS 的 `Ld/Link.ld` 中，APP 的 `FLASH ORIGIN` 为代码别名 `0x4000`，`LENGTH` 为 48 KiB，对应 Flash 物理起点 `0x08004000`。V1、V2 都链接到运行地址。将 V2 放到暂存区时，保存的是这份 BIN 的原始字节，安装时再复制到运行区。

修改 APP 后，编译并重新打包。WiFi 版可用 `build.ps1 -Toolchain $gcc -RefreshPackage` 明确替换旧的上传包。普通的 WiFi APP 发布只需要上传新的 `OTA_APP_V2_wifi.bin`，设备按 PC3 后查询主题的最新文件。

读者自行构建时，工具链版本和 RT-Thread 的编译时间字段可能改变 BIN 长度或 CRC。以本次构建的报告和包头为准。教程列出的 CRC 来自当时的板测。

## 在电脑上验证

完成各阶段构建后，可以用 Windows 主机 GCC（如 MinGW-w64）运行下列测试。测试通过内存模型模拟 Flash，WiFi 阶段使用模拟 ESP-AT 和示例云响应。无需连接开发板或填真实云配置。

```powershell
.\work\01-button\OtaTools\test.ps1 -HostCompiler gcc
.\work\02-serial\OtaTools\test_serial.ps1 -HostCompiler gcc
.\work\03-wifi\OtaTools\test_wifi.ps1 -HostCompiler gcc
```

本教程整理时使用沁恒 EVT 重新生成并编译了三个工程，检查了入口地址、Flash 和 RAM 边界、HEX/BIN 一致性以及 APP 包。按键版恢复测试、串口版 13 项测试和 WiFi 版 15 项测试通过。串口和 WiFi 版的实物结果见 [实测记录](validation.md)。
