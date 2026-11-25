# 第一阶段 按键更新

我先把新版 APP 预存在 CH32V307 的内部 Flash。PC3 只负责请求升级，完整实验用来验证分区、Flash 擦写和带偏移地址的 APP 启动。

1. 按 [构建说明](build.md) 生成按键阶段的完整烧录文件 `factory_v1_with_v2.hex`，用 WCH-Link 烧录并校验。
2. PC0、PC1 为低电平点亮。PC3 配置为上拉输入，按键另一端接 GND。首次启动时，旧 APP 点亮 PC0。
3. 松开后按 PC3 至少约 40 ms。APP 保存请求并复位，Bootloader 校验暂存的 V2，然后复制到 APP 运行区。复制期间 PC0 闪烁。
4. 安装完成后自动进入新版 APP，PC1 常亮。按复位键后仍亮 PC1，说明已经从 Flash 启动新版。

```mermaid
flowchart LR
    A["V1 · PC0 常亮"] --> B["PC3 保存请求并复位"]
    B --> C["Bootloader 校验暂存 BIN"]
    C --> D["写入 APP 运行区"]
    D --> E["V2 · PC1 常亮"]
```

Bootloader 在每次上电或复位时先运行。没有升级请求时，它检查有效 APP 并跳转。有升级请求时，它负责验证和写入。只有在新的 APP 主函数运行后才点亮 PC1。

最早的独立裸机示例用于摸清链接地址和 Flash 布局。仓库第一阶段采用后来实物跑通的原 RT-Thread 工程版本。若要复现 V1 到 V2 的灯光变化，重新烧录同一阶段的完整 factory 文件。
