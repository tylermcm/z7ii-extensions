# 对焦改进 / Focus improvements

## 遮挡后找回主体

在「自定义设定菜单 → a14 遮挡后找回主体」中选择 ON 或 OFF。从 v0.47.0 起，视频拍摄菜单末尾也有这个开关，适用于视频 AF-C 或 AF-F 的主体跟踪。两个菜单共用设置。默认关闭，设置保存在加载卡的 `EXTENSIONS/REACQDEV.CFG`。

在照片模式选择 **AF-C → 主体跟踪**，对准目标后半按快门或按住 AF-ON。启用后，模块在低置信度时用最近可靠的位置引导原厂匹配。该位置从最后一次可靠匹配起保留 400 毫秒，辅助匹配之间至少间隔 80 毫秒。禁用时，主体跟踪使用原厂匹配流程。 [主体跟踪操作](subject-tracking.md)

菜单、设置保存和匹配回退已通过离线检查。

## Reacquire after occlusion

Open **Custom Settings Menu → a14 Reacquire after occlusion** and choose ON or OFF. Starting with v0.47.0, the end of the Movie Shooting Menu offers the same switch for Subject tracking in movie AF-C or AF-F. Both menus share one setting. It defaults to off and is saved in `EXTENSIONS/REACQDEV.CFG` on the module card.

In photo mode, select **AF-C → Subject tracking**, aim at the subject, and hold a half-press or AF-ON. When enabled, the module uses the last reliable position to guide native matching during low-confidence frames. The position expires 400 ms after the last reliable match, and assisted matches are at least 80 ms apart. With the switch disabled, subject tracking uses the native matching path. [Subject tracking controls](subject-tracking.md)

Menu navigation, settings persistence, and matcher fallback passed offline checks.

## 版本更新 / Version history

### v0.1.0-preview.28

- 加入「遮挡后找回主体」。照片 AF-C 主体跟踪可使用最近可靠位置引导低置信度画面的匹配，开关随 SD 模块设置保存。
- Added Reacquire after occlusion for photo AF-C subject tracking. Low-confidence frames can use the last reliable position to guide matching, and the setting is saved with the SD module preferences.
- 最近可靠位置保留 400 毫秒，辅助匹配最短间隔为 80 毫秒。可在设定菜单即时启停，默认关闭。
- The last reliable position remains available for 400 ms, and assisted matches are at least 80 ms apart. The Setup Menu switch takes effect immediately and defaults to Off.
