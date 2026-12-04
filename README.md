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


## 不同循环节大小下的ALU指令CPI测量(tests/test_inst_alu.c)
- Total Inst = 1000000
- 循环节大小 = 2: CPI = 2.000
- 循环节大小 = 3: CPI = 2.000
- 循环节大小 = 4: CPI = 2.000
- 循环节大小 = 5: CPI = 2.000
- 循环节大小 = 6: CPI = 2.000
- 循环节大小 = 7: CPI = 2.000
- 循环节大小 = 8(no icache thrashing): CPI = 2.000
- 循环节大小 = 8(icache thrashing): CPI ~ 40.000