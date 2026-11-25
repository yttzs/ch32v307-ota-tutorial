# 第二阶段 串口更新

第二轮移除出厂包中的 V2，改为让电脑通过串口把新 APP 写进暂存区。这样可以验证新的镜像来自串口传输。

| CH32V307 USART1 | USB 转串口 |
| --- | --- |
| PA9 TX | RX |
| PA10 RX | TX |
| GND | GND |

用 3.3 V UART 电平，电脑串口设置为 115200、8N1。本机实测使用 COM5，其他电脑按系统分配的端口修改。

1. 烧录本阶段的 `factory_serial_v1.hex`，复位后 PC0 常亮。
2. 按 PC3 进入 Bootloader 接收模式，PC0 慢闪。关闭占用该端口的其他工具。
3. 在生成的 `work/02-serial` 目录运行发送器。脚本用 Windows 串口接口，默认无需安装 pyserial。

```powershell
python .\uart_ota.py --port COM5 --baud 115200 --probe
python .\uart_ota.py --port COM5 --baud 115200 --bin .\dist\OTA_APP_V2.bin --version 2
```

发送器先握手，再发长度、版本和整包 CRC。APP 以最多 256 字节分包传送，Bootloader 回传已接收偏移。每帧从 `55 AA` 开始，后面是命令、序号、长度、负载和 CRC32。相同序号的重发会得到已缓存的应答，避免同一数据重复写 Flash。

```mermaid
sequenceDiagram
    participant P as 电脑 Python
    participant B as CH32V307 Bootloader
    participant A as 新 APP
    P->>B: HELLO 与 BEGIN
    loop 逐包发送并确认偏移
        P->>B: DATA + 偏移 + 文件内容
        B-->>P: ACK + 下一个偏移
    end
    P->>B: END
    B->>B: 校验整包并提交，复位后安装
    B->>A: 跳转到新版 APP
    A-->>P: OTA_APP_STARTED + 版本和 CRC
```

发送进度达到 100% 时，脚本还会等待匹配的新版启动报告。实测曾在 100% 后卡在提交阶段，读回状态区后才定位到 Flash 擦除问题。修复后通过 COM5 完成了 V2 安装和复位读回。见 [排查记录](validation.md)。
