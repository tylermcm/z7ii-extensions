# 肩屏长曝光倒计时 / Control-panel exposure countdown

[English](#english)

需要 Nikon Z 7II 和 `1.70-r5.1` 或 `1.70-r5` 宿主。从 v0.39.3 起，模块加载后自动启用。选择 1″–30″ 的普通定时快门拍照，肩屏在曝光开始后显示剩余秒数，并在曝光结束后恢复普通拍摄信息。范围包括 1/3 EV 和 1/2 EV 的中间档。

显示按原厂实际曝光剩余时间向上取整到秒。30″ 档的实际定时约为 32 秒，所以肩屏可能从 32 秒开始。1″ 档的数字只会短暂出现。延长快门档位继续使用尼康原厂倒计时。

独立测试模块已在 Z 7II 实机验证 M 档、单张、机械快门的 15″ 和 30″ 曝光。其余档位通过 ARM 回放检查。若某档显示异常，拍摄结束后可在「设定菜单 → 导出日志」保存日志，查看其中的 `[shoulder_countdown]`。 [导出日志](firmware-version.md#导出日志--export-log)

## English

Requires a Nikon Z 7II with host firmware `1.70-r5.1` or `1.70-r5`. Starting with v0.39.3, the countdown is active when the module loads. Choose a standard timed shutter speed from 1″ to 30″. The control panel shows the remaining seconds during exposure and returns to the normal shooting display when the exposure ends. This includes the intermediate 1/3 EV and 1/2 EV settings.

The remaining exposure time rounds up to the next whole second. The camera times the 30″ setting at about 32 seconds, so the countdown may start at 32. At 1″, the number appears only briefly. Extended shutter speeds continue to use Nikon's countdown.

The standalone test module displayed the countdown at 15″ and 30″ on a Z 7II in mode M with single-frame release and the mechanical shutter. The remaining speeds were checked in ARM replay. If the countdown behaves unexpectedly, use **Setup Menu → Export log** after the exposure and check the `[shoulder_countdown]` section. [Export log](firmware-version.md#导出日志--export-log)
