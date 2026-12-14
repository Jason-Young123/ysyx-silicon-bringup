# WiFi Scanner

## 构建、接线与按键

沿用当前工程的 `ecos build --project .`，烧录新生成的 `build/retrosoc_fw.bin`。bin/ 中既有文件均为历史固件，未替换。本次完整系统在 ECOS SDK 3.0.0、RV32E/ILP32E、GCC 14.2.0 下交叉编译通过。

ESP-01S 使用已验证的原厂 AT 1.2.0.0 固件，须提前通过 CH340 配置为 9600 baud、8N1、无流控，并确认断电后保存。开发板 H1 插座对应 GPIO0_25（TX）和 GPIO0_26（RX），拔掉 CH340、自环线后断电安装 ESP-01S。控制台 UART0 仍为 115200。扫描只需 ESP-01S 正常供电，不需要热点密码、联网或修改 AT 固件。

菜单第三页右下角：WiFi Scan（Coremark 之后）。进入自动扫描。每页 3 个 AP，按 RSSI 由强到弱排列；LCD 显示 SSID、RSSI、信号条、信道和加密方式。数码管显示有效 AP 总数。K0 下一页（首尾循环），K1 重新扫描，双键返回菜单。无网络和错误时可按 K1 重试。扫描期间不读按键、不刷新 LCD；扫描结束或超时后恢复交互，避免破坏连续 UART 接收。键须松开后再选择。最多保存 64 个最强 AP，原始响应缓冲区 16 KiB。如扫描不完整，LCD 标注 Partial 或显示错误；最多等待约 15 秒（加首次握手时间）。支持 UTF-8 SSID 原字节存储，现有 ASCII 字库下每个非 ASCII 字符显示一个问号，长名称截断并显示 >。

## 驱动

- include/wifi.h：GPIO 软件 UART、AT 文本事务、扫描结构和解析接口。
- src/wifi.c：沿用已验证的 GPIO 复用及绝对 MTIME 时间调度。默认 9600 baud（2604 ticks/bit），将检测到起始位后的采样偏移由 3/8 bit 提前到 1/4 bit，以补偿 GPIO/MTIME 访问及 I-Cache miss 延迟。include/wifi.h 中 WIFI_RX_EARLY=0 可恢复 3/8 bit 进行对照。GPIO0 只修改对应 TX/RX 位，LCD 和 AHT20 引脚保留。
- RX 热循环无函数调用、无每字节栈读写，不再在字符之间匹配 AT 终止行。连续接收至约 32.8 ms 静默窗口，再由 C 检查末尾的完整 OK/ERROR/FAIL 行；若尚未结束，立即按原事务截止时间继续接收。timeout_ms 不是固定等待时间，仅为异常超时上限（可能额外经过一个静默窗口及当前字符时间）。串口帧错误（起始位/停止位）、满缓冲区及超时分别返回错误，扫描仅解析完整换行记录。
- TX 保留经过诊断验证的绝对 bit deadline、字节间隔，最后一个 LF 的停止位保持高电平，提前进入 RX。首次准备时发送 ATE0 并短暂等待回显排空，然后握手、查询 station 模式；若 AP-only 则使用当前模式配置启用 Station，不写默认 Flash 配置。
- 扫描完成后才执行解析、排序、界面绘制。无动态分配、无 printf、无全屏 framebuffer；驱动包含 16 KiB 静态原始接收缓冲、应用包含 64 条 AP 记录。现有驱动资源仍保留。WiFi 事务独占 CPU/GPIO0，不支持并行刷新 LCD，也没有实现异步 TCP/+IPD 或 HTTP 数据流解析；这些留给后续联网应用。
- 既有诊断固件 bin/wifi_soft_at_v2.bin 未改，Scanner 使用 src/wifi.c 而非硬件 UART1。

## 测试

```sh
gcc -std=c11 -Wall -Wextra -Werror -DWIFI_HOST_TEST -Iinclude src/wifi.c tests/host/test_wifi_scan.c -o /tmp/test_wifi_scan
/tmp/test_wifi_scan
python3 tests/host/test_wifi_rx_model.py build/retrosoc_fw.txt
```

第二个测试对编译后的 RX 例程执行简化 RV32E 指令/UART 波形模型，验证连续接收、静默窗口、满缓冲和超时；并可模拟 4 行、每行 8 字节的直接映射 I-Cache。在假设 150 ticks 额外 cache line miss 代价的模型中，默认 1/4 bit 偏移通过连续 256 字节接收测试。该结果不是实际 SoC 周期级仿真，不能代替真机。主机测试还覆盖扫描文本及终止行识别。完整固件已交叉编译通过。

## UART FRAME ERROR 排查

1. 编译烧录新版系统，ESP-01S 仍保持 9600 8N1，无流控。
2. 电脑运行 `python -m serial.tools.miniterm COM3 115200 --filter direct`，进入 WiFi Scan。
3. 查看 `[WIFI]` 日志阶段（AT handshake / AT retry / CWMODE query / CWLAP scan）及 `status / rx / raw`。status=0 表示成功；status=3 表示帧错误，此时 raw=2 表示起始位采样时已为高，raw=3 表示停止位采样时仍为低；rx 是成功存储的字节数。raw=1 表示接收窗口结束，并非必然错误。失败时还输出最多 48 字节的尾部 HEX。
4. 若仍出现帧错误，可先把 include/wifi.h 中 WIFI_RX_EARLY 改成 0 对照；若仍不稳定，可用 CH340 将 ESP-01S 的默认波特率设为 4800（AT+UART_DEF=4800,8,1,0,0），确认断电重启后 4800 下 AT 返回 OK，再将 WIFI_BAUD 改为 4800u，重新编译烧录。ESP 和开发板必须使用相同波特率。
5. 如果旧诊断固件也不能正常 AT/G/CWLAP，重新检查模块供电、接线和波特率。若旧固件正常而 Scanner 不正常，优先根据上述日志定位程序时序问题。
