# Z 7II 双 EXPEED 6 USB GDB 测试包

适用 Z 7II C 1.70-r5 双 E6 宿主。主、副 E6 分别运行自己的调试工作任务。副 E6 的检查点经 r5 共享邮箱交给主 E6，由同一个 USB MTP/PTP 会话回传电脑。卡上使用 `Z72APP.BIN` 和 `Z72SLV.BIN`，`PC` 目录和本说明留在电脑上。

## 构建和连接

从仓库根目录构建主副检查点模块和配套 ELF。

```sh
python3 -B tools/usb_gdb/build.py --output-dir artifacts/usb-gdb-checkpoint
```

1. 按[开发者模式说明](../../docs/developer-mode.md)使用 `deploy artifacts/usb-gdb-checkpoint` 启动主副检查点模块，确认两个 E6 就绪。
2. 在设定菜单选择 **USB GDB: Enable**，确认显示 **USB GDB: Ready**。若 USB 接通时机身菜单不可用，先拔线并启用，再接回。USB 端使用 MTP/PTP 模式，关闭占用相机的其他程序。
3. 运行 `python3 -B artifacts/usb-gdb-checkpoint/PC/bridge.py`。Windows 使用系统 MTP 驱动和 `comtypes` 时，在命令末尾加 `--wpd`，无需将相机接入 WSL。默认使用 PyUSB 和 libusb。
4. 在另一个终端启动 `gdb-multiarch` 或 `arm-none-eabi-gdb`。桥接脚本打印 **Main E6** 和 **Slave E6** 两组命令，端口默认为 `127.0.0.1:2331` 和 `127.0.0.1:2332`。运行整组命令，以本次开机的地址加载对应 ELF。

桥接程序启动时查询加载地址，等待客户端时释放 USB。GDB 连接时重新排队并核对地址。若地址变化，请使用新打印的命令。执行 `detach`、断开连接或客户端连续 60 秒没有发送数据时，桥接程序释放相机并继续监听。请勿用 `usb-run` 包住整个监听进程。手动接入 WSL 的设备需执行 usbipd detach 才会交还 Windows。

## 验证主副切换

先连接 **Main E6**。GDB 停在 `z72_debug_checkpoint` 后，运行以下命令。

```gdb
info registers
bt
x/6i $pc
p debug_counter
continue
p debug_counter
detach
```

`continue` 运行至下一个检查点，第二次读取时计数应增加 1。`detach` 后留在同一个 GDB，粘贴 **Slave E6** 的一整组命令，再做一次同样的验证。副 E6 使用自己的 ELF、寄存器、调用栈和计数。两边分离后，可以用 **Main E6** 那组命令切回主 E6，计数应接着之前的主侧值继续增长。整个过程保持桥接脚本运行和 USB 线连接。

仅当前目标中到达检查点的模块任务暂停，USB 和原厂任务继续运行。桥接失联时，主副侧各自有约 8 秒的暂停超时。测试结束后退出桥接，关机并等访问灯熄灭，再开机回到稳定组合。使用 WSL 时可运行 `usbipd detach --busid <BUSID>` 释放相机。

本版提供检查点、通用寄存器、模块镜像、有限的栈快照和示例变量。任意地址断点、指令单步、修改寄存器、修改内存和整机暂停均超出本版范围。相机运行期授权需要每次开机在菜单里开启。

需要观察自己的代码时，可把 `worker.c` 中 `debug_iteration()` 的计数逻辑换成待调试的工作，再用 `z72_debug_checkpoint()` 标记可暂停的位置。把检查点放在模块自己的工作任务中，并在到达前释放它持有的共享资源。`bt` 可观察该任务的调用链，`frame 1` 可切换到检查点的调用者。
