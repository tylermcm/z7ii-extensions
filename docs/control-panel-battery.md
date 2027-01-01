# 控制面板电量显示 / Control panel battery %

[English](#english)

需要 Nikon Z 7II 和 `1.70-r5.1` 或 `1.70-r5` 宿主。在「设定菜单 → 控制面板电量显示」（「电池信息」的下一项）中选择「启用」后，肩屏（控制面板）的电池图标左侧显示电量百分比。**默认关闭**，与后屏的[电量百分比显示](battery-percent.md)分别设置。设置保存在模块加载卡的 `EXTENSIONS/PANELBAT.CFG`（FAT32 使用 `Z72EXT` 目录）。`1.70-r4` 宿主隐藏该菜单项。

<img src="images/z7ii-control-panel-battery-camera.png" alt="Z 7 II 实机满电时，后屏显示 100%，肩屏显示 99 / Z 7 II at full charge with 100% on the rear screen and 99 on the top panel" width="480">

v0.43.0 实机验收照片。满电时后屏显示 100%，肩屏显示 99。

Z 7 II hardware check for v0.43.0. At full charge, the rear screen reads 100% and the top panel reads 99.

<img src="images/z7ii-control-panel-battery-camera-menu-zh.png" alt="Z 7 II 设定菜单中的后屏电量和控制面板电量均为 ON / Both battery display switches are On in the Z 7 II Setup Menu" width="480">

旧版设定菜单实机截图，后屏和肩屏电量开关均已开启。 / Both battery display switches are enabled in the camera’s Setup Menu.

<details>
<summary>菜单与肩屏模拟图 / Emulated menu and panel views</summary>

<img src="images/z7ii-control-panel-battery-menu-zh.png" alt="简体中文与繁体中文菜单和选项页" width="640">
<img src="images/z7ii-control-panel-battery-menu-en.png" alt="English menu and its On/Off page" width="640">
<img src="images/z7ii-control-panel-battery.png" alt="从肩屏实机日志绘制的数字 67 / Panel showing 67, rendered from a camera log" width="350">

</details>

- 显示 1 到 99，满电也显示 99。数字使用原厂曝光补偿的两位数位置，中间的空隙是小数点的位置。肩屏芯片没有百分号图形，所以只显示数字。
- 设置曝光补偿后，该位置照常显示曝光补偿值（视频模式下只有 ± 图标），归零后重新显示电量。原厂隐藏电池图标时，数字也会隐藏，例如按住释放模式键或 ISO 键时。
- 设置闪光补偿后，肩屏左侧会出现原厂闪光补偿图标，旁边的数字仍是电量。
- 拍摄长曝光时，[肩屏长曝光倒计时](shoulder-countdown.md)照常显示，电量数字保留。
- 照片取景中，电量变化后约 3 秒内更新。在菜单、回放和视频模式下，要等原厂下次刷新肩屏才会更新，在此之前可能是旧值。
- 安装电池手柄时，显示当前供电电池的电量。使用 AC 适配器供电时不显示数字。

本次实机验收确认了满电显示。作者此前用基于 v0.39.4 的测试模块在 Z 7 II 上核对了开关、取景、菜单、回放、视频、曝光补偿及 ISO 键。电量变化、视频曝光补偿、闪光补偿、释放模式键、长曝光倒计时、电池手柄和 AC 适配器另有 ARM 回放记录。如果没有显示电量，可在「设定菜单 → 导出日志」查看 `[control_panel_battery]` 中的状态和读数。

## English

Requires a Nikon Z 7II with host firmware `1.70-r5.1` or `1.70-r5`. Set **Setup Menu → Control panel battery %** (right after **Battery info**) to **Enable** to show the battery percentage to the left of the battery icon on the control panel (top display). The setting is **off by default** and separate from the rear-screen [Battery percentage display](battery-percent.md). It is saved in `EXTENSIONS/PANELBAT.CFG` on the module card, under `Z72EXT` on FAT32. The menu item is hidden on `1.70-r4`.

- The number runs from 1 to 99, so a full battery also reads 99. It uses the two digits of Nikon's exposure compensation display, and the gap between them is where the decimal point goes. The panel's chip has no percent sign, so only the number appears.
- When exposure compensation is set, Nikon's value takes this spot. In video mode, only Nikon's ± icon appears. The battery number returns when compensation is back at 0. The number also disappears whenever Nikon hides the battery icon, for example while you hold the ISO or release mode button.
- When flash compensation is set, Nikon's flash compensation icon appears at the left of the panel. The digits beside it still show the battery.
- During a long exposure, the [exposure countdown](shoulder-countdown.md#english) shows as usual, and the battery number stays.
- In photo live view, a new percentage appears within about 3 seconds. In menus, playback, and video mode, it waits for Nikon's next panel refresh and may be out of date until then.
- With a battery grip, the number is for the battery supplying power. No number appears when an AC adapter supplies power.

The photo above verifies the full-charge display on a Z 7 II. The contributor previously checked the switch, live view, menus, playback, video, exposure compensation, and the ISO button on a camera using a build based on v0.39.4. ARM replay also covered changing charge, video exposure compensation, flash compensation, the release-mode button, the exposure countdown, a battery grip, and an AC adapter. If the reading is missing, use **Setup Menu → Export log** and check the status and readings under `[control_panel_battery]`.

Implementation by tylermcm. [PR #43](https://github.com/JKWTCN/z7ii-extensions/pull/43)
