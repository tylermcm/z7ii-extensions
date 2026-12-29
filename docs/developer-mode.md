# 开发者模式

适用安装 `1.70-r5` 宿主的 Nikon Z 7II。使用 v0.47.0 或更新的卡载组合，在「设定菜单」最下面打开「开发者模式」。首次使用为 OFF。选 ON 并按 OK，然后用 USB 线连接电脑。开关保存到实际加载模块的卡，重启后会恢复上次选择。

电脑端需要 Python 3.12 和 PyUSB。Windows 可用 usbipd 将相机接入 WSL，也可以用已配置 libusb 的 Windows 环境。取景和单张拍摄下载还需要 gphoto2。以下命令从仓库根目录运行。

```sh
python3 -B tools/z72_dev.py status
python3 -B tools/z72_dev.py preview artifacts/dev-preview
python3 -B tools/z72_dev.py capture artifacts/dev-capture
python3 -B tools/z72_dev.py boot-status
```

## 上传和试启动

候选模块目录应放入同一次构建的主副 E6 功能镜像，命名为 `Z72APP.BIN` 和 `Z72SLV.BIN`。例如，可以使用 `extensions/build_modules.py` 的成对输出。上传前检查 `boot-status` 返回的启动卡。A 用 `--card cfb`，B 用 `--card sd`。

```sh
python3 -B tools/z72_dev.py check-pair artifacts/candidate
python3 -B tools/z72_dev.py stage artifacts/candidate --card cfb
python3 -B tools/z72_dev.py activate PACKAGE_ID
```

相机将配对包写入卡上的 `Z72DEV` 目录，读回 CRC32 一致后才保存为 `.PAK`。把命令中的 `PACKAGE_ID` 替换为上传返回的包号。提交后，用机身电源开关关机，等卡访问灯熄灭后再开机。

```sh
python3 -B tools/z72_dev.py wait-boot PACKAGE_ID
python3 -B tools/z72_dev.py rollback
```

`wait-boot` 会检查实际运行的包号和主副 E6 就绪状态。试启动选择只使用一次。再次正常关机开机后，运行 `wait-boot stable` 检查是否回到根目录的稳定组合。若候选包尚未启动，`rollback` 会取消排队。收工后可在相机上将开发者模式切回 OFF。

双 E6 GDB 检查点可以作为候选模块试启动。 [构建及调试说明](../tools/usb_gdb/README.md)

## English

**Developer mode**, labelled **开发者模式**, is at the bottom of the Setup Menu. It is off on first use. It remembers the last selection on the card that loaded the modules. Use a v0.47.0 or newer card package with the `1.70-r5` host. Set the mode to ON before connecting USB.

Use Python 3.12 and PyUSB on the computer. The `preview` and `capture` commands also require gphoto2. The command examples above run from the repository root.

Put the main and secondary images from the same build in one folder as `Z72APP.BIN` and `Z72SLV.BIN`. Run `boot-status` to identify the startup card and use `stage` with `--card cfb` for A or `--card sd` for B. The camera verifies the uploaded pair by reading it back and checking CRC32. Use the returned package ID with `activate`, then power the camera off and on with its switch, waiting for the card access light to go out. Use `wait-boot PACKAGE_ID` to check the running pair. The next cold start returns to the stable pair. Use `rollback` to cancel a trial that is still queued and `wait-boot stable` to verify the return.

The paired GDB checkpoint images can be staged as a trial. [Build and debugging instructions](../tools/usb_gdb/README.md)
