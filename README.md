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
DEV=$(sudo blkid -L YSYX-HFPLnk)
echo "$DEV"
sudo mkdir -p /mnt/hfplink
sudo mount -t vfat -o sync "$DEV" /mnt/hfplink
sudo cp -v ./build/retrosoc_fw.bin /mnt/hfplink/
sync
```

### 5. 检查烧录结果（WSL）

```bash
sudo umount /mnt/hfplink
sudo mount -t vfat -o ro "$DEV" /mnt/hfplink
cat /mnt/hfplink/STATE.TXT
```

烧录成功时板上蓝色led闪烁并显示：

```text
write successful !!!
```

### 6. 开发板运行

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

## 图标式菜单与游戏 UI 改版

`docs/ui_preview.png` 为使用实际 C 渲染代码生成的 RGB565 模拟 LCD 预览（3 倍最近邻放大，非真机照片）。

- 菜单：2×2 图标卡片，每页 4 个 App、现有 9 个 App 共三页；K0 上一个、K1 下一个，首尾循环并自动翻页；短按双键确认。当前选择用青色描边和文字高亮。所有原有 App 保留。
- 俄罗斯方块：10×20 格，保留七袋随机、预览、原有左右移动、长按连发、短按双键旋转、长按双键软降及升级 LED 闪烁。LCD 右侧显示累计 SCORE、LEVEL、LINES、NEXT。采用经典 Nintendo 式消行积分，以屏幕显示的等级 1 对应传统等级 0；满 10 行升级，消行分数按升级前的等级计算，累计分不清零。经典规则本身可包含软降积分；本工程按需求采用仅消行计分模式，普通下落、移动、旋转、软降和未消行的锁定均不加分。等级 1–15 的重力间隔沿用原项目针对板卡的 800、700、600、520、450、390、340、290、250、210、175、145、120、100、80 ms，软降间隔 60 ms。15 级后保持最高速度；原工程的简化旋转踢墙继续保留，并非完整 NES/SRS 复刻。物理四位数码管显示累计总分，超出 9999 时饱和显示 9999；LCD 保留完整七位总分。
- Space Shooter：菜单中位于 Tetris 之后。K0/K1 左右移动（短按一步、长按连续移动），自动射击。击毁敌机 +100 分，每击毁 5 架提升一级（最高 8 级），敌机/敌弹和陨石刷新逐渐加快；陨石不可击毁。被敌弹击中、撞敌机或陨石即 GAME OVER；同时长按 K0+K1 1 秒主动结束。结果界面等待释放并再次按任意键返回菜单。使用 16×14 格、8×8 预打包 RGB565 精灵、行占用掩码和差分渲染，约 560 字节双视图状态，无全屏 framebuffer。
- Mario：原有 32 关、地图、道具、人物和敌人逻辑不变，8 个世界采用统一深色调并保留不同环境配色；顶部左侧金币、右侧心形生命图标及独立计数，保留中部强化状态提示。初始生命值 2，额外生命奖励仍有效。长按双键 1.5 秒主动结束（避免与正常跑跳操作冲突），GAME OVER 或通关结果显示金币及剩余生命，任意新按键返回菜单。
- Lissajous：增加标题、频率比、图案序号、控制提示、坐标轴和边框；为 HUD 留出空间，正弦 LUT 幅度从 56 改为 48，频率与相位不变。Langton Ant、Game of Life 采用统一的配色、图案切换提示卡和 DISPLAY OVER 卡，并保留原始 64×64 网格、状态更新、规则及局部绘制算法。Life 灭绝后显示 EXTINCT 卡。
- 贪食蛇：保留 19×19 可玩区域及现有按键、碰撞、速度逻辑；显示分数和速度等级，增加方向蛇头、身体色与食物图案。每吃 10 个食物提速一级，速度等级从 01 到 11。
- 性能：保留原 LCD QSPI 批量发送驱动。菜单同页切换仅重画两个卡片边框和标签（共 1800 像素），完整页面间切页复用卡片背景，第三页仅清除多余的卡片区域；图标为 24×24 的 2-bit 索引图。俄罗斯方块保留位掩码碰撞和新旧形状差分重绘，同色连续 1–4 格用一次预打包 LCD 窗口传输；空白格走纯色快速路径，较长消行重绘分段传输。蛇每步只更新尾部、旧头和新头（正常移动 3 个 4×4 小块，吃食物时额外刷新必要 HUD/食物），不进行全屏刷新。图标和方块纹理占用少量静态只读数据，文字、图标共用原 2400-byte 临时缓冲区，没有增加全屏 framebuffer；冷启动 UI 和消行逻辑从游戏热循环分离。
- 编译：使用原命令 `ecos build --project .`，烧录新生成的 `build/retrosoc_fw.bin`。本次只更新源码，`bin/` 内均为原仓库保留的历史固件，不能代表本次 UI。

| 消除行数 | 积分（乘当时等级） |
| --- | ---: |
| 1 | 40 |
| 2 | 100 |
| 3 | 300 |
| 4 | 1200 |

## System + CoreMark 更新

默认 main.c 恢复应用菜单，Weather 后新增 Coremark。完整系统的预编译固件为 bin/system_coremark.bin；旧 bin 文件均保留。

- Snake：双键持续 2 s 主动结束；按住双键时暂停蛇移动，避免退出手势被撞墙打断。
- Tetris：双键持续 2 s 主动结束，保持原有短双键旋转与 250 ms 软降。
- Shooter：原双键 1 s 退出机制不变。
- Mario：初始 3 条生命，双键结束阈值延长到 4 s，保留移动/跳跃行为。
- 游戏结束统一 KEY0 重玩，KEY1 菜单；按住导致结束的键必须先松开，再进行选择。
- Lissajous / Ant / Life：高对比新配色；KEY1 结束后 KEY0 从 P01 重新演示、KEY1 菜单。
- Music：C01 每单位时长 220→250 ms、C02 140→160 ms；统一结束卡片，KEY0 从 C01 重播，KEY1 菜单。播放中的原切曲/结束行为保留。
- Weather：刷新间隔 4→2 s，任意键退出后不再等待第二次按键。
- Coremark：运行中任意键取消，结束页 KEY0 重测/KEY1 返回；带检测的菜单版成绩含轮询开销。独立标准版的原 BIN 和源码仍保留，详见 coremark/README.md。

为了兼容 GCC 14 的 RV32E 构建，原测试文件 test_id.c 仅将 CSR 指令的 Zicsr 选项移入局部汇编，不改变其读 CSR 功能。

## MineSweep 更新

- 新增 MineSweep（Shooter 后、Mario 前），菜单现在 11 个 App、3 页。
- Snake/Shooter 双键持续 3 秒，Tetris/Mario 双键持续 4 秒主动结束。Tetris 保留 250 ms 双键软降启动延迟和 60 ms 软降间隔、短双键旋转及原消行规则。
- 扫雷：9×9、10 雷、首次实际揭开时读取 MTIME 随机布雷；首次格及其邻居无雷，0 格通过迭代队列展开连通空白区及边界数字。揭开 71 个非雷格获胜，旗子是辅助标记，不要求全部插旗。
- K0 向下、K1 向右，长按连移，边缘循环。双键短按（小于 600 ms）揭开/拔旗；600 ms 至不足 3 s 后松开插旗；连续双键 3 s 主动结束，不会先插旗。已揭开的格不响应揭开/插旗，但可正常移走光标。HUD 显示插旗数 Fxx/10，数码管记录首次揭开后的秒数。
- 游戏结束区分 YOU WIN / YOU LOSE / MANUALLY TERMINATED；输赢时短暂展示雷及错误旗，之后 KEY0 重玩、KEY1 返回菜单。退出手势先完整释放。
- 渲染采用原创暗色 RGB565 预旋转 12×12 格子贴图（8064 字节只读常量），正常移动仅两次 LCD 窗口写入，揭开仅更新新增格，插旗仅更新目标格及计数。81 字节棋盘、81 字节迭代队列，不使用全屏 framebuffer、堆分配或递归。
- 本版预编译固件：bin/system_minesweeper.bin，原历史固件保留。编译仍使用 ecos build --project .。
