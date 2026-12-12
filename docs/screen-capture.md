# 屏幕截图

在照片模式进入「自定义设定菜单 → f2 自定义控制」，选择 Fn1、Fn2、AF-ON、辅助选择器中央或录像键，在「按下」中选择「屏幕截图」。按 OK 保存后会返回 f2 总览。首次使用时没有分配按键。选择「无」或重新分配该按键可取消截图绑定。

![f2 自定义控制总览中，Fn1 已分配为屏幕截图 / Fn1 assigned to Screen capture in the f2 overview](images/z7ii-screen-capture-fn1.png)

在「设定菜单 → 屏幕截图」选择输出格式，首次使用默认只勾选 JPEG。JPEG 和 BMP 可同时勾选，至少保留一种。选「保存」应用更改，直接返回会放弃本次修改。设定菜单右侧显示当前格式，同时选择两种格式时显示 `--`。

| 设定菜单入口 / Setup Menu entry | 格式选择 / Format selection |
| --- | --- |
| ![设定菜单中的屏幕截图项，右侧显示 JPEG](images/z7ii-screen-capture-setup.jpg) | ![截图格式页面，JPEG 已勾选，BMP 未勾选，下方为保存](images/z7ii-screen-capture-formats.jpg) |

在菜单、实时取景或回放界面按一下已分配的按键。实时取景截图包含取景画面和界面信息，回放截图包含信息文字和图标。拍摄或录像期间暂停截图。

两种格式都保存到加载 `Z72APP.BIN` 的卡。

- JPEG 使用原厂照片编号，保存到 `DCIM`，可以在机内回放和放大。背屏截图的 JPEG 主图为 2160 × 1440。
- BMP 保留 720 × 480 的背屏分辨率。exFAT 保存到 `EXTENSIONS/SHOTS/`，FAT32 保存到 `Z72EXT/SHOTS/`。文件从 `Z72S0001.BMP` 开始编号，已有文件会被跳过。

格式和按键分别保存在同卡配置目录中的 `SHOTFMT.CFG` 和 `SHOTKEY.CFG`。

若截图失败，可在「设定菜单 → 导出日志」导出卡上的 `Z72DGnnn.LOG`，其中的 `[screenshots]` 段记录截图状态和最近一次写卡结果。

截图功能源自 tylermcm 的贡献。 [PR #13](https://github.com/JKWTCN/z7ii-extensions/pull/13)

## English

In photo mode, open **Custom Settings Menu → f2 Custom controls**. Choose Fn1, Fn2, AF-ON, the sub-selector center, or the movie-record button, then select **Screen capture** under **Press**. Press **OK** to save and return to the f2 overview. The feature starts with no button assigned. Select **None** or assign another function to remove the binding.

In **Setup Menu → Screen capture**, select your output formats. JPEG is selected by default. Select JPEG, BMP, or both, then choose **Save** to apply the selection. Going back discards pending changes. The Setup Menu shows the current format and displays `--` when both are selected.

Press the assigned button once in a menu, live view, or playback. Live view captures the preview and on-screen information. Playback captures the information overlay and icons. Capture is suspended during shooting or movie recording.

Both formats go to the card that loaded `Z72APP.BIN`.

- JPEG uses the native photo numbering in `DCIM` and can be viewed and zoomed in camera. Rear-monitor JPEGs have a 2160 × 1440 main image.
- BMP keeps the 720 × 480 rear-monitor resolution. The folder is `EXTENSIONS/SHOTS/` on exFAT or `Z72EXT/SHOTS/` on FAT32. Numbering starts at `Z72S0001.BMP` and skips existing files.

Format and button assignments are stored in `SHOTFMT.CFG` and `SHOTKEY.CFG` in the settings folder on the same card.

If capture fails, use **Setup Menu → Export log**. The `[screenshots]` section of `Z72DGnnn.LOG` records the capture status and most recent write result.

Based on tylermcm’s contribution. [PR #13](https://github.com/JKWTCN/z7ii-extensions/pull/13)
