# YSYX CoreMark 1.0：菜单版与原版

## 默认系统构建

```sh
ecos build --project .
```

烧录 build/retrosoc_fw.bin，或者使用本包内已交叉编译的 bin/system_coremark.bin（未上板验证）。菜单最后一页 Temp/Hum 之后为 Coremark；双键按下释放进入。按任意键取消正在进行的 Performance / Validation Run；取消会丢弃当次成绩，LCD 显示 MANUALLY TERMINATED 和 NO RESULT。结束页按 KEY0 从 Performance Run 重新跑，KEY1 返回菜单；两键同时按下在结果页不执行操作，且必须先释放触发结束的按键。

菜单版在链表查找/合并、矩阵行/输出元素、状态机段落和计时边界设置轻量 MMIO 按键轮询。按键检测开销计入测试时间；CRC 和迭代规则不变，但这不是未修改的标准 CoreMark，不能将其得分直接与原版标准成绩比较。显示 SCORE POLLED，UART 输出注明 Menu CoreMark (polled)。极短按键脉冲若完全落在轮询间隔之间可能被漏采，实际取消延迟需要上板验证。不会在计时区间刷新 LCD 或打印进度。

退出使用专用 RV32E 非局部返回上下文（ra、sp、s0、s1），立即离开计算路径。重新运行由官方初始化函数重建所有静态工作区；取消结果全部清零。两组测试校验成功且各正式执行至少 10 秒时才显示有效分数。UART 会保留已完成阶段的日志（如果在验证阶段取消，性能阶段的既有日志仍在），但 LCD 不显示取消结果。当前时钟参数沿用实测 25 MHz。

## 原版独立跑分

- bin/coremark.bin 是上一版未经菜单取消检测的独立 BIN，原封不动保留。
- coremark 核心官方文件及 coremark.md5 保持原样（md5sum -c coremark.md5 可检查）。
- standalone/ 保存上一版 port 和 UI 实现；如需重新编译独立版本，备份当前 ecos-example.yml 后使用 ecos-example-coremark.yml 覆盖它，再执行 ecos build --project .。独立入口是 main_coremark.c。
- main.c 为系统入口，main1.c 为原系统入口备份；ecos-example-system.yml 与默认菜单构建相同，只改用 main1.c。
- cancellable/ 是仅插入取消检测的三份派生计算文件，默认菜单构建使用它们。
- CoreMark 编译选项仍为 -Os -fno-unroll-loops -falign-loops=8 -falign-functions=8，RV32E / ILP32E，静态工作空间 2000 B，软件浮点与 64 位运算用于报告。

## 验证

使用 ECOS SDK 3.0.0、GCC 14.2.0 RV32E 编译链接完整菜单系统。官方六个文件 MD5 检查通过。宿主机模拟计时/按键测试覆盖多个计算位置取消、验证阶段取消、取消后的重新执行、两组 CRC、无成绩取消页与结果页。Tetris 输入状态机测试覆盖短双键旋转、250 ms 软降、2 s 双键终止及释放后重新计时。实际 LCD、按键、硬件功耗和得分仍待上板验证。

补充：原版独立构建清单也已通过同一工具链的交叉编译链接（30,828 bytes）。菜单模拟按键序列测试通过：一轮游戏结束后 KEY0 重启、KEY1 返回，再进入 Temp/Hum，退出时不等待额外按键。
