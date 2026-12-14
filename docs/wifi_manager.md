# WiFi Manager

在真机已通过 9600 baud 的 WiFi Scanner 修复版基础上扩展。菜单第三页右下角的原 WiFi 图标保留，名称为 WiFi Mgr（卡片宽度限制为 9 个字符），App 标题 WiFi Manager。其他应用及历史 BIN 保留。

`wifi_manager_preview.png` 为实际 C 渲染函数在 host RGB565 LCD mock 中生成的 3 倍像素预览，不是真机照片。

## 构建与接线

`ecos build --project .`，烧录新生成的 `build/retrosoc_fw.bin`。bin/ 原有文件是历史固件，不代表本次修改。ESP-01S 原厂 AT 1.2.0.0，沿用已验证的 9600 8N1 无流控配置。H1 GPIO0_25 TX、GPIO0_26 RX，无 CH340/自环线。UART0 (COM3) 115200 输出调试状态。

## WiFi 列表

进入自动扫描一次，每页 3 个，当前项高亮。支持首尾循环及自动翻页。已连接 AP 永远是第 1 项，其余按 RSSI 从强到弱显示；若已连接 AP 未进入扫描结果（含超过最强 64 个的情况），额外将该 AP 置顶。以实际 BSSID 匹配显示绿色勾。断开/切换网络后依据当前关联状态重新排列，不破坏原扫描数组的 RSSI 顺序。数码管仍显示扫描结果数量。

| 按键 | 功能 |
| --- | --- |
| KEY0 / KEY1 单击 | 上一项 / 下一项（松开立即生效，无双击等待） |
| KEY0 / KEY1 长按 | 400 ms 后连续选择（约 105 ms 重复，实际速度受 LCD 更新影响） |
| 双键短按 | 连接当前项，若已连接则打开 CONNECTED |
| 双键长按 2 s | 达到阈值即返回 Menu，显示完成后才等待松开以避免误触 |

不再启用双击操作；要重新扫描，请退出并重新进入 WiFi Manager。两次快速连按同一键按两个独立单击处理。扫描/AT 连接阶段软件 UART 独占 CPU，不响应按键，不更新显示。扫描通常几秒，15 秒为扫描超时上限，连接通常数秒，30 秒为关联 AT 事务超时上限；并非固定延迟。中文 SSID 以 UTF-8 原字节用于连接，而当前 LCD 用问号显示非 ASCII 字符。SSID 为空的隐藏网络本版不支持手动录入名称。

## Menu WiFi 图标

菜单进入时从上次已验证的关联状态立即绘制右上角绿色 WiFi 图标（14×10 px）。连接/断开后的查询更新状态，所有菜单页共享图标。菜单空闲约 1 s 后用只读 AT+CWJAP_CUR? 短查询，之后已连接每 5 s、未连接每 15 s 查询；最近有菜单按键导航时推迟至少 800 ms。单次 AT 接收超时上限为 400 ms（另加发送/初始化时间），明确 No AP 立即移除图标，连续两次查询失败亦隐藏图标。短查询期间可能暂时无法处理按键；其他 App 及 UART 实时收发热循环内不进行菜单状态轮询。图标代表 WiFi AP 关联状态，不等价于通过 Internet 连通性检测。

`menu_wifi_icon_preview.png` 为实码渲染的菜单顶部图标预览。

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

参数：标题、调用方字符缓冲区、缓冲区容量（含 NUL）、最少字符数、是否隐藏输入。可传入已初始化的字符串作为初始内容；取消或 LCD 绘制错误会清零传入缓冲区。键盘独占 LCD 和两个 KEY，返回后由调用方恢复其原界面。双键长按达到阈值时不等待松手，调用方应先恢复画面，再通过 key_gesture_reset 或等效输入门控等待旧手势释放。支持全部可打印 ASCII（空格由 SP 输入），非 ASCII 输入、光标文字内编辑暂不支持。

- KEY0 右移，KEY1 下移，边缘循环；400 ms 长按连移。
- 双键短按输入字符或执行功能键；长按满 2 s 直接取消输入，无需松手。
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
| 双键长按 2 s | 忽略（松开时也不会触发断开）；须通过 KEY1 Back 返回列表 |

失败卡片 KEY0 重试（重新输入密码）、KEY1 回列表。错误原因取自固件返回码，仅供排查。开放网络直接尝试关联。没有 EEPROM 写入，没有使用保存默认设置的 AT 指令；密码、AT 临时命令与收到的连接回复在事务完成后尽量清零，不打印密码。不会修改 ESP-01S 已经存在的历史默认配置或其自动连接选项。

参考 Espressif 2016 AT 指令集： https://www.espressif.com/sites/default/files/4a-esp8266_at_instruction_set_en_v1.5.4_0.pdf

## 性能与 UART 故障定位

接收汇编 wifi_rx_burst、9600 baud、1/4 bit 默认采样偏移沿用真机通过版。不加入 LCD、KEY、文本解析或日志到 UART 热循环；一段连续接收结束后通过约 32.8 ms 静默窗口识别完整 AT 终止行。WiFi Manager 连接/断开查询支持终止行后出现异步状态通知。现有扫描严格终止规则不变。USB UART0 日志在接收后输出阶段/状态/字节数/raw，连接及状态相关命令不输出响应 HEX。

status=0 成功；status=3 UART 帧错误，raw=2 起始位错误、raw=3 停止位错误，rx 是已接收字节数；raw=1 通常表示静默窗口结束。若仍发生帧错误，可将 include/wifi.h 的 WIFI_RX_EARLY 改成 0 对照；必要时 ESP 和开发板同时改至 4800 baud。接收、发送为同步独占式；目前不支持后台接收 +IPD 数据或处理异步连接变更。

同页列表选择只重绘两行；键盘移动仅重绘两个键格，输入仅刷新密码栏。共享原 2400-byte RGB565 文本缓冲，无新增全屏 framebuffer、动态分配或 EEPROM。键盘及共用手势统一封装在 src/Vkeyboard.c、include/Vkeyboard.h，按 MTIME 计时，支持低 32 位回绕。

## 主机及编译验证

```sh
gcc -std=c11 -Wall -Wextra -Werror -DWIFI_HOST_TEST -Iinclude src/wifi.c tests/host/test_wifi_scan.c -o /tmp/test_wifi_scan
/tmp/test_wifi_scan
gcc -std=c11 -Wall -Wextra -Werror -DWIFI_HOST_TEST -Iinclude src/wifi.c tests/host/test_wifi_manager.c -o /tmp/test_wifi_manager
/tmp/test_wifi_manager
gcc -std=c11 -Wall -Wextra -Werror -DKEY_GESTURE_HOST_TEST -Iinclude src/Vkeyboard.c tests/host/test_key_gesture.c -o /tmp/test_key_gesture
/tmp/test_key_gesture
gcc -std=c11 -O2 -ffunction-sections -fdata-sections -Iinclude tests/host/render_wifi_ui.c -Wl,--gc-sections -o /tmp/render_wifi_ui
/tmp/render_wifi_ui
python3 tests/host/test_wifi_rx_model.py build/retrosoc_fw.txt
```

上述测试分别验证扫描解析、新连接命令和状态解析、连续单击/双键短按/长按阈值触发/去抖/回绕、置顶顺序、图标显示及清除、UI 渲染边界及简化 RV32E 软件 UART 连续接收。完整系统交叉编译通过；上一版连接/断开已由用户真机验证，本次的退出时序、空闲状态查询和菜单图标仍需真机验证。
