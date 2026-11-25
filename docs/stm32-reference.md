# 附录 STM32F103C8T6 到 CH32V307

我从 B 站的 STM32 OTA 教程开始理解 Bootloader 和 APP 分区。手头的早期材料包含 STM32CubeMX／Keil 工程、串口发送脚本和 WiFi OTA 笔记。以下摘出移植时实际用到的内容。

| 对照 | STM32F103C8T6 | CH32V307 |
| --- | --- | --- |
| 核心 | Cortex-M3 | 青稞 RISC-V |
| APP 配置 | Keil IROM1 Start `0x08004000`、Size `0xC000` | MRS `Link.ld` 的 FLASH ORIGIN `0x4000`、LENGTH 48 KiB |
| 导出 BIN | `fromelf --bin` 从 AXF 导出 | `riscv-none-embed-objcopy -O binary` 从 ELF 导出 |
| 启动 APP | 取向量表中的 MSP 和复位入口，重定位 VTOR | 按沁恒 IAP 实例跳转到 APP `_start`，启动代码设置 SP、GP、mtvec 等 |
| 下载后安装 | 先理解地址偏移、校验和重启 | 按键暂存、串口、WiFi 连续验证同一种 APP 布局 |

旧笔记的 48 KiB APP 地址写法有笔误。对于 64 KiB Flash、前 16 KiB 给 Bootloader 的 C8T6，APP 的物理范围应为 `0x08004000–0x0800FFFF`，长度 `0xC000`。新工程保留 16 KiB 引导分区与 48 KiB APP 的实验设计，CH32V307 的额外空间用于暂存和记录。

早期串口发送的核心可以缩成以下两行，实际实验由发送器打开串口并写出数据。

```python
port.write(bytes([0x55, 0xAA]))
port.write(app_bin)
```

这个旧流程只说明电脑发送了字节。我在 CH32V307 串口版加入长度、数据偏移、CRC、逐包应答和新 APP 的启动报告。早期 STM32 WiFi 工程的源码可见局域网 HTTP 下载和超时结束逻辑，WiFi 版的巴法云查询、长度判断和 CRC 比对则在 CH32V307 上完成了板测。

![从 STM32 到 CH32V307 的项目历程](images/learning-path.svg)
