# WiFi Scanner

## 构建、接线与按键

沿用当前工程的 `ecos build --project .`，烧录新生成的 `build/retrosoc_fw.bin`。bin/ 中既有文件均为历史固件，未替换。本次完整系统在 ECOS SDK 3.0.0、RV32E/ILP32E、GCC 14.2.0 下交叉编译通过。

ESP-01S 使用已验证的原厂 AT 1.2.0.0 固件，须提前通过 CH340 配置为 9600 baud、8N1、无流控，并确认断电后保存。开发板 H1 插座对应 GPIO0_25（TX）和 GPIO0_26（RX），拔掉 CH340、自环线后断电安装 ESP-01S。控制台 UART0 仍为 115200。扫描只需 ESP-01S 正常供电，不需要热点密码、联网或修改 AT 固件。

菜单第三页右下角：WiFi Scan（Coremark 之后）。进入自动扫描。每页 3 个 AP，按 RSSI 由强到弱排列；LCD 显示 SSID、RSSI、信号条、信道和加密方式。数码管显示有效 AP 总数。K0 下一页（首尾循环），K1 重新扫描，双键返回菜单。无网络和错误时可按 K1 重试。扫描期间不读按键、不刷新 LCD；扫描结束或超时后恢复交互，避免破坏连续 UART 接收。键须松开后再选择。最多保存 64 个最强 AP，原始响应缓冲区 16 KiB。如扫描不完整，LCD 标注 Partial 或显示错误；最多等待约 15 秒（加首次握手时间）。支持 UTF-8 SSID 原字节存储，现有 ASCII 字库下每个非 ASCII 字符显示一个问号，长名称截断并显示 >。

## 驱动

- include/wifi.h：GPIO 软件 UART、AT 文本事务、扫描结构和解析接口。
- src/wifi.c：使用相同的 GPIO 复用设置、绝对 MTIME 时间调度、9600 bit ticks（2604）、3/8 bit 起始采样偏移，复用实际验证的 RV32E 连续接收算法。GPIO0 只修改对应 TX/RX 位，LCD 和 AHT20 引脚保留。
- RX 热循环无函数调用、无每字节栈读写，使用 ra 的滚动四字节窗识别 CRLF 后的终止行。除正常缓冲写入外，只有候选终止行才读取此前字节核对前缀和行边界，避免将 NOK、XERROR、SSID 等误认为结束。正常扫描行以右括号结束，快速跳过。收到独立的 OK/ERROR/FAIL 行即返回，timeout_ms 仅限制异常情况。串口帧错误、满缓冲区和未收到结束行分别返回错误；扫描仅解析完整换行记录。
- TX 保留经过诊断验证的绝对 bit deadline、字节间隔，最后一个 LF 的停止位保持高电平，提前进入 RX。首次准备时发送 ATE0 并短暂等待回显排空，然后握手、查询 station 模式；若 AP-only 则使用当前模式配置启用 Station，不写默认 Flash 配置。
- 扫描完成后才执行解析、排序、界面绘制。无动态分配、无 printf、无全屏 framebuffer；驱动包含 16 KiB 静态原始接收缓冲、应用包含 64 条 AP 记录。现有驱动资源仍保留。WiFi 事务独占 CPU/GPIO0，不支持并行刷新 LCD，也没有实现异步 TCP/+IPD 或 HTTP 数据流解析；这些留给后续联网应用。
- apps/wifi.c / apps/wifi1.c 的旧诊断源码保留，Scanner 使用 src/wifi.c 而非硬件 UART1。

## 测试

```sh
gcc -std=c11 -Wall -Wextra -Werror -DWIFI_HOST_TEST -Iinclude src/wifi.c tests/host/test_wifi_scan.c -o /tmp/test_wifi_scan
/tmp/test_wifi_scan
python3 tests/host/test_wifi_rx_model.py build/retrosoc_fw.txt
```

第二个测试是对编译后的 RX 例程进行简化 RV32E 指令执行与 UART 波形模型测试，用于检查提前结束、错误行、无终止超时、满缓冲及连续接收逻辑，不是 SoC 周期级仿真，也不能替代真机。主机解析测试覆盖实测响应格式、UTF-8、转义、隐藏 SSID、非法字段、截断和最强 64 条排序；通过 ASan/UBSan 检查。完整新固件交叉编译已通过，真实板卡的 I-Cache 布局、提前终止追加逻辑及长时间稳定性仍需重新验证。
