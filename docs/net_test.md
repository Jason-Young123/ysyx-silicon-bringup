# Net Test

## 操作

1. 首先在 WiFi Mgr 中连接可访问互联网的 2.4 GHz WiFi。
2. 返回菜单，在第 4 页打开 Net Test。
3. KEY0 上一项，KEY1 下一项；首尾循环，5 项/页，自动翻页。
4. 同时短按双键并松开：测一次 ICMP Ping，右侧首先显示 PING...，之后显示毫秒数或错误状态。每个地址保留最近一次结果，重新进入 App 后清空。
5. 双键长按满 2 秒立即回菜单；正在执行同步 AT 事务时不插入按键轮询，完成后恢复按键检测（若仍按住双键，会从恢复检测时重新计时）。
6. WIFI ONLINE 表示已关联且获得 IPv4 地址，不保证互联网可达。JOIN WIFI FIRST 表示应先连接 WiFi。App 不改变密码、关联配置或 ESP Flash。

网站：bing.com、amazon.com、baidu.com、google.com、github.com、qq.com、bilibili.com、taobao.com、jd.com、163.com。附带 8.8.8.8、1.1.1.1 作为不需要 DNS 的对照地址。

| 显示 | 含义 |
| --- | --- |
| -- | 未测试 |
| PING... | 正在测试 |
| 42ms | ESP 返回的 ICMP RTT，示例为 42 毫秒 |
| TIMEOUT | AT 超时或模块报告 Ping 超时 |
| FAIL | ESP 返回 ERROR，可能是 DNS 失败、ICMP 被禁止、目标无响应等 |
| UARTERR | 软件 UART 帧错误 |
| OFFLINE | 未获取可用 WiFi 关联/IP |
| ERROR | 其他驱动/协议错误 |

老固件命令格式为 `AT+PING="bing.com"`，解析 `+<time>` 和独立的 `OK` 行，兼容新式 `+PING:<time>`。只有收到有效数值及成功终止行才报告延迟。不是从主控发送指令到收到 UART 响应的总耗时；不测速 HTTP/TCP。服务器拒绝 ICMP 并不代表网站不可访问。Ping 的 AT 等待上限为 8 秒，通常在收到完整终止行及短空闲窗口后返回，而非等待满 8 秒。失败时还会重新检查关联/IP。

参考：Espressif ESP8266 AT Instruction Set v1.5.4，AT+PING（2016），https://www.espressif.com/sites/default/files/4a-esp8266_at_instruction_set_en_v1.5.4_0.pdf

## 公共 API

`include/net.h` / `src/net.c`：

- `net_ping(host, &rtt_ms)`：0 成功；负数表示失败。仅成功更新 RTT。
- `net_connect(host, port, NET_TCP/NET_UDP)`：单连接；切换 ESP 至 CIPMUX=0、CIPMODE=0，并尝试关闭 CIPDINFO。旧固件不支持 CIPDINFO 时沿用长度-only +IPD 格式。
- `net_send(data, length)`：单次 1–2048 字节，按 CIPSEND 的 > 提示后发送确切长度，等待 SEND OK。
- `net_recv(buffer, capacity, timeout_ms)`：正数为收到字节数，0 为对端关闭且数据已读完，负数为错误/超时；按 +IPD 声明长度收取二进制数据，保留本次收包中的剩余数据。UDP 作为字节流提供，不保留数据报边界。
- `net_close()`：关闭单连接。失败后可能需要重启 ESP 恢复同步。NET_SSL 保留枚举但明确返回不支持，不假设旧固件能校验远端证书。

`include/http.h` / `src/http.c`：

- `http_get(host, port, path, body, capacity, &response)`
- `http_post(host, port, path, content_type, request_body, request_length, body, capacity, &response)`
- 支持明文 HTTP/1.0 GET/POST、HTTP 状态码、Content-Length 或连接关闭定界的响应体。完整响应才能返回成功（非 2xx 也可能成功收到 HTTP 响应，需另查 status_code）。
- 请求总长上限 2048 字节，响应头上限 2048 字节；不支持 HTTPS、自动重定向、chunked 或 gzip，不适合传递账号密码和隐私。仅建议在可信网络测试非敏感数据。

当前 Net Test 仅调用 Ping。TCP/UDP/HTTP API 是同步、单 socket 的后续扩展基础。软件 UART 没有硬件 FIFO/中断持续收包，必须独占 GPIO 和 CPU，事务中不要同时刷新 LCD、输出调试日志或并发调用 WiFi API；任意时刻主动推送、长时间连续大流量的数据并不能保证不丢失。共享 AT 捕获缓冲 16 KiB，socket 未读数据上限 8 KiB；溢出显式报错，不默默截断。该设计面向短报文和请求/响应，不是通用异步网络协议栈。

## 验证

使用原有 ECOS SDK 3.0 目标、RV32E/ILP32E 进行交叉编译。Net Test 沿用现有软件 UART 接收汇编与发送时序，新增的二进制收发入口复用已有原语。主机模拟测试覆盖 Ping 成功/超时/错误/截断、分片 +IPD、二进制内容、TCP 发送终止和 HTTP 内容长度/溢出/不支持编码等情况。

尚未连接用户真机逐个测试网站，TCP/UDP/HTTP 的 AT 兼容性仍待上板验证。模拟测试并不意味着所有外部网站均支持 ICMP。

编译：`ecos build --project .`，烧录 `build/retrosoc_fw.bin`。
`docs/net_test_preview.png` 是由实际 C UI 绘制代码及模拟 LCD 生成的 3 倍预览，示例延迟并非真机测量。
