# WiFi Manager

在真机已通过 9600 baud 的 WiFi Scanner 修复版基础上扩展。菜单第三页右下角的原 WiFi 图标保留，名称为 WiFi Mgr（卡片宽度限制为 9 个字符），App 标题 WiFi Manager。其他应用及历史 BIN 保留。

`wifi_manager_preview.png` 为实际 C 渲染函数在 host RGB565 LCD mock 中生成的 3 倍像素预览，不是真机照片。

## 构建与接线

`ecos build --project .`，烧录新生成的 `build/retrosoc_fw.bin`。bin/ 原有文件是历史固件，不代表本次修改。ESP-01S 原厂 AT 1.2.0.0，沿用已验证的 9600 8N1 无流控配置。H1 GPIO0_25 TX、GPIO0_26 RX，无 CH340/自环线。UART0 (COM3) 115200 输出调试状态。

## WiFi 列表

进入自动扫描，按 RSSI 从强到弱显示，每页 3 个，当前项高亮。支持首尾循环及自动翻页。数码管显示扫描结果数量，最多保留 64 个；若已连接 AP 不在扫描结果中，附加其当前关联状态行，以便管理连接。实际 BSSID 匹配显示绿勾，读取状态失败则取消标记，不假定上次结果仍有效。每次成功扫描、连接、断开及返回列表时重新查询或刷新关联状态；不执行后台自动轮询。

| 按键 | 功能 |
| --- | --- |
| KEY0 / KEY1 单击 | 上一项 / 下一项（单击在双击窗口结束后生效） |
| KEY0 / KEY1 长按 | 400 ms 后连续选择（约 105 ms 重复，实际速度受 LCD 更新影响） |
| 任一单键双击 | 重新扫描。例外：已连接项 KEY0 双击直接打开 CONNECTED；KEY1 双击始终扫描 |
| 双键短按 | 连接当前项，若已连接则打开 CONNECTED |
| 双键长按 2 s | 返回 Menu，先完整松开 |

双击窗口 260 ms；双键短按不触发单键动作。扫描/AT 连接阶段软件 UART 独占 CPU，不响应按键，不更新显示。扫描通常几秒，15 秒为扫描超时上限，连接通常数秒，30 秒为关联 AT 事务超时上限；并非固定延迟。中文 SSID 以 UTF-8 原字节用于连接，而当前 LCD 用问号显示非 ASCII 字符。SSID 为空的隐藏网络本版不支持手动录入名称。

## 虚拟键盘 API

`src/Vkeyboard.c` 和 `include/Vkeyboard.h` 提供通用阻塞式接口：

```c
#include "Vkeyboard.h"

char text[65] = {0};
vkeyboard_result_t result = vkeyboard_read("Enter text", text, sizeof(text), 0u, false);
if (result == VKEYBOARD_OK) {
    // Use text (NUL terminated).
}
```

参数：标题、调用方字符缓冲区、缓冲区容量（含 NUL）、最少字符数、是否隐藏输入。可传入已初始化的字符串作为初始内容；取消或 LCD 绘制错误会清零传入缓冲区。键盘独占 LCD 和两个 KEY，返回后由调用方恢复其原界面。支持全部可打印 ASCII（空格由 SP 输入），非 ASCII 输入、光标文字内编辑暂不支持。

- KEY0 右移，KEY1 下移，边缘循环；400 ms 长按连移。
- 双键短按输入字符或执行功能键；长按 2 s 取消输入。
- ABC/abc 切换大小写，!?#/a-z 切换符号，SP 空格，DEL 删除末尾字符，OK 提交，ESC 取消。
- 密码以星号掩码显示，新字符短暂显示约 700 ms；超过显示宽度时仅显示尾部，右侧显示字符数量。
- WiFi 密码缓冲区最多 64 个 ASCII 字符，WPA/WPA2 最少 8 个；开放网络无需输入。WEP 等实际支持能力由 ESP AT 固件决定。符号页含 32 个标点并重复 0~3，其他数字可随时返回字母/数字页。

## 连接与状态页

连接采用 `AT+CWJAP_CUR="ssid","password","bssid"`；BSSID 明确指定目标 AP，支持转义反斜杠、双引号、逗号，拒绝 AT 控制字符。使用 `AT+CWJAP_CUR?` 查询关联，老固件若报 ERROR 则尝试只读 `AT+CWJAP?`；`AT+CIFSR` 获取 STA IP；`AT+CWQAP` 断开。连接成功必须经查询核实实际 BSSID。关联已建立但尚无 IP 或 IP 查询失败时，状态页显示 IP PENDING。

| 按键 | CONNECTED |
| --- | --- |
| KEY0 单击 | Details：SSID、IP、BSSID、RSSI、信道；详情页 KEY0 返回状态 |
| KEY1 单击 | Back：状态页回列表，详情页回状态页 |
| 双键短按 | 断开当前连接、确认状态后回列表 |
| 双键长按 2 s | 回菜单（不断开） |

失败卡片 KEY0 重试（重新输入密码）、KEY1 回列表。错误原因取自固件返回码，仅供排查。开放网络直接尝试关联。没有 EEPROM 写入，没有使用保存默认设置的 AT 指令；密码、AT 临时命令与收到的连接回复在事务完成后尽量清零，不打印密码。不会修改 ESP-01S 已经存在的历史默认配置或其自动连接选项。

参考 Espressif 2016 AT 指令集： https://www.espressif.com/sites/default/files/4a-esp8266_at_instruction_set_en_v1.5.4_0.pdf

## 性能与 UART 故障定位

接收汇编 wifi_rx_burst、9600 baud、1/4 bit 默认采样偏移沿用真机通过版。不加入 LCD、KEY、文本解析或日志到 UART 热循环；一段连续接收结束后通过约 32.8 ms 静默窗口识别完整 AT 终止行。WiFi Manager 连接/断开查询支持终止行后出现异步状态通知。现有扫描严格终止规则不变。USB UART0 日志在接收后输出阶段/状态/字节数/raw，连接及状态相关命令不输出响应 HEX。

status=0 成功；status=3 UART 帧错误，raw=2 起始位错误、raw=3 停止位错误，rx 是已接收字节数；raw=1 通常表示静默窗口结束。若仍发生帧错误，可将 include/wifi.h 的 WIFI_RX_EARLY 改成 0 对照；必要时 ESP 和开发板同时改至 4800 baud。接收、发送为同步独占式；目前不支持后台接收 +IPD 数据或处理异步连接变更。

同页列表选择只重绘两行；键盘移动仅重绘两个键格，输入仅刷新密码栏。共享原 2400-byte RGB565 文本缓冲，无新增全屏 framebuffer、动态分配或 EEPROM。键盘手势独立由 src/key_gesture.c 实现，按 MTIME 计时，支持低 32 位回绕。

## 主机及编译验证

```sh
gcc -std=c11 -Wall -Wextra -Werror -DWIFI_HOST_TEST -Iinclude src/wifi.c tests/host/test_wifi_scan.c -o /tmp/test_wifi_scan
/tmp/test_wifi_scan
gcc -std=c11 -Wall -Wextra -Werror -DWIFI_HOST_TEST -Iinclude src/wifi.c tests/host/test_wifi_manager.c -o /tmp/test_wifi_manager
/tmp/test_wifi_manager
gcc -std=c11 -Wall -Wextra -Werror -DKEY_GESTURE_HOST_TEST -Iinclude src/key_gesture.c tests/host/test_key_gesture.c -o /tmp/test_key_gesture
/tmp/test_key_gesture
gcc -std=c11 -O2 -ffunction-sections -fdata-sections -Iinclude tests/host/render_wifi_ui.c apps/app_menu.c -Wl,--gc-sections -o /tmp/render_wifi_ui
/tmp/render_wifi_ui
python3 tests/host/test_wifi_rx_model.py build/retrosoc_fw.txt
```

上述测试分别验证扫描解析、新连接命令和状态解析、单双击/双键/长按/去抖/回绕、UI 渲染边界及简化 RV32E 软件 UART 连续接收。完整系统交叉编译通过；真实 ESP 固件的 CWJAP_CUR 连接/断开以及实体按键手感仍需真机验证。
