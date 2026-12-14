# YSYX Silicon Bring-up

## 项目简介

本仓库用于一生一芯（YSYX）2306 期芯片的回片功能测试，基于 StarrySky-L4-C3 开发板及 ECOS Embedded SDK 3.0，开展板载外设验证、嵌入式应用开发及 CoreMark 性能测试。

- 开发板：StarrySky-L4-C3
- 开发环境：Windows 11 + WSL2 Ubuntu 22.04
- 开发工具：ECOS Embedded SDK 3.0

## 操作备忘录

### 1. 编译固件（WSL）

在项目根目录执行：

```bash
ecos build --project .
```

编译产物：`build/retrosoc_fw.bin`。

### 2. 串口调试（Windows PowerShell）

```powershell
python -m serial.tools.list_ports
python -m serial.tools.miniterm COM3 115200 --filter direct
```

打开串口后，按下开发板 RESET 键即可查看启动日志。使用 `Ctrl+]` 退出串口终端。

### 3. USB 设备直通（Windows PowerShell）

连接开发板，将 LINK 开关拨至烧录模式，重新上电。

```powershell
usbipd list
```

寻找 VID:PID 为 `1a86:5722` 的 USB 大容量存储设备：

```text
1-8    1a86:5722    USB 大容量存储设备
```

以管理员身份执行：

```powershell
usbipd bind --busid 1-8
usbipd attach --wsl --busid 1-8
```

BUSID 以实际识别结果为准，`bind` 通常仅需执行一次。

### 4. 固件烧录（WSL）

在项目根目录执行：

```bash
sudo python3 hfplink_wsl.py /path/to/test/bin --write
```

在跳出的提示行中输入 `FLASH` 即可进行烧录。

### 5. 开发板运行

- 关闭开发板电源。
- 将 LINK 开关拨回运行模式。
- 重新上电运行。
- 打开 Windows 串口终端，观察程序输出及运行现象。

## 参考资料

- [ECOS Embedded SDK](https://github.com/openecos-projects/embedded-sdk)
- [ECOS 官方文档](https://embedded.openecos.com/)
- [ECOS 开发入门](https://embedded.openecos.com/zh-cn/latest/page/brd/starry-sky-l/v4.0/)
- [ECOS 快速上手](https://embedded.openecos.com/zh-cn/latest/page/sdk/v3.0/quickstart/)
- [板卡教程](https://fa45epzd9c7.feishu.cn/wiki/IZSWwfrChiQmbVkvMIqc988Kntd)




## CPU 主频测量(utils/measure.py)

- Expected Frequency : 25 MHz
- Measured Frequency : 24.999649 MHz
- Relative Deviation : 0.001404%
- Measurement Method : CLINT mtime + Windows perf_counter_ns
- Samples            : 31


## 性能测量

- ICache Hit，普通 ALU 指令: 2 cycles
- ICache Miss，外部取指: ~75 cycles
- 普通Load: ~75 cycles
- 普通Store: ~75 cycles


## 系统应用与按键操作

系统采用图标式菜单，每页显示 4 个 App，目前共 12 个 App、3 页：

- Menu（系统菜单）：KEY0 选择上一个应用，KEY1 选择下一个应用，支持自动翻页及首尾循环；同时短按双键进入当前选中的应用。

- Snake（贪吃蛇）：19×19 游戏区域，通过吃食物增加长度和分数，每吃 10 个食物提升一级速度。KEY0 相对当前方向向左转，KEY1 相对当前方向向右转；撞墙或撞到自身时游戏结束，同时长按双键 2 秒可主动结束游戏。

- Tetris（俄罗斯方块）：10×20 游戏区域，支持方块预览、消行计分及逐级提速，共15个速度等级。LCD 显示累计分数、等级、消除行数和下一方块，数码管显示累计总分。KEY0 向左移动，KEY1 向右移动，长按单键连续移动；同时短按双键旋转方块，同时长按双键加速下落，持续3秒主动结束游戏。

- Shooter（太空射击）：控制飞船躲避敌机、敌方子弹及陨石，并自动发射子弹攻击敌机。每击毁一架敌机获得100分，每击毁5架提升一级难度。KEY0 向左移动，KEY1 向右移动，支持长按连续移动；发生碰撞或同时长按双键2秒时游戏结束。

- MineSweep（扫雷）：9×9 游戏区域，随机分布10枚地雷，首次揭开必然安全，支持空白区域自动展开。KEY0 向下移动光标，KEY1 向右移动光标，支持长按连续移动及边界循环；同时短按双键揭开格子或拔旗，同时长按双键400 ms至不足2秒后松开插旗，持续2秒主动结束游戏。揭开全部安全格获得胜利，踩雷则失败，分别显示 YOU WIN、YOU LOSE 或 MANUALLY TERMINATED。

- Mario（平台冒险）：包含8个世界、32个关卡，支持金币收集、道具强化、敌人对抗及关卡挑战，初始生命值为3。屏幕顶部显示金币数量、当前世界及剩余生命值。按住 KEY0 向当前朝向移动，快速双击 KEY0 改变朝向；KEY1 控制跳跃，按住 KEY1 可提高跳跃高度；同时长按双键3秒主动结束游戏。

- Lissajous（李萨如图形）：展示不同频率比及相位关系下的10种李萨如曲线。KEY0 切换下一种图案，KEY1 结束演示。

- Ant（兰顿蚂蚁）：展示兰顿蚂蚁在不同演化规则下形成的复杂图案，共6种演示模式。KEY0 切换下一种模式，KEY1 结束演示。

- Life（康威生命游戏）：展示元胞自动机在不同初始状态下的演化过程，共6种演示模式。KEY0 切换下一种模式，KEY1 结束演示。

- Music（音乐播放器）：通过板载蜂鸣器播放4首内置音乐，支持单曲循环播放，LCD 显示曲目名称，数码管显示曲目编号。KEY0 切换下一首音乐，KEY1 停止播放。

- Weather（温湿度监测）：通过 AHT20 传感器获取当前环境温度及相对湿度，每2秒自动刷新显示，按下任意键直接返回菜单。

- Coremark（处理器性能测试）：执行 CoreMark 1.0 性能测试及正确性验证，完成后显示跑分、CoreMark/MHz、迭代次数、测试耗时及 CRC 校验结果。测试过程中按下任意键可主动终止跑分，显示 MANUALLY TERMINATED，不保留本次测试成绩。

- WiFi Scan（无线网络扫描仪）：进入时自动扫描 2.4 GHz WiFi，LCD 按信号强度由强至弱显示 SSID、RSSI（dBm）、信道和加密方式，每页 3 个 AP，数码管显示扫描到的 AP 数。KEY0 下一页（循环），KEY1 重新扫描，双键返回菜单。扫描期间专用软件 UART 独占 CPU，不响应按键；接收数据后通过约 33 ms 静默窗口识别完整 AT 结束行，15 秒仅为扫描超时上限。UART0 输出错误阶段及帧错误类型，便于真机定位。中文等非 ASCII 名称保留原始 UTF-8，LCD 暂以问号代替。不需要连接热点；ESP-01S 必须预先设置为 9600 8N1 无流控。详见 docs/wifi_scanner.md。
