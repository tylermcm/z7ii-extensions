# 屏幕截图

<a id="movie-capture"></a>
## 视频待机和菜单截图 · v0.46.0

在[视频 g2 自定义控制](g2-custom-controls.md)中将「屏幕截图」分配给 Fn1、Fn2、AF-ON 或辅助选择器中央，可截取视频待机画面和菜单。其他可分配按键在待机时可截图，进入菜单后保留原厂操作。录像中和视频回放时不截图。开始录像或切换拍摄模式会取消尚未保存的截图。

待机截图支持常规视频和 Open Gate，保留画面比例、主体框、双眼框以及宽区域 L、C1／C2 的外框。下图来自不同场景，左图是旧版漏框现象，右图显示修复后的外框。

| 修复前 · 1080p 30 | 修复后 · 2160p 30 |
| --- | --- |
| ![旧版宽区域 L 待机截图只有主体框和眼框，缺少外框](images/movie-af/wide-l-1080p-before.png) | ![宽区域 L 的红色外框、眼框和候选框同时保留](images/movie-af/wide-l-2160p.png) |

## 照片 f2 与输出格式

在照片模式进入「自定义设定菜单 → f2 自定义控制」，选择 Fn1、Fn2、AF-ON、辅助选择器中央或录像键，在「按下」中选择「屏幕截图」。按 OK 保存后会返回 f2 总览。首次使用时没有分配按键。选择「无」或重新分配该按键可取消截图绑定。

![f2 自定义控制总览中，Fn1 已分配为屏幕截图 / Fn1 assigned to Screen capture in the f2 overview](images/z7ii-screen-capture-fn1.png)

在「设定菜单 → 屏幕截图」选择输出格式，首次使用默认只勾选 JPEG。JPEG 和 BMP 可同时勾选，至少保留一种。选「保存」应用更改，直接返回会放弃本次修改。设定菜单右侧显示当前格式，同时选择两种格式时显示 `--`。

| 设定菜单入口 / Setup Menu entry | 格式选择 / Format selection |
| --- | --- |
| ![设定菜单中的屏幕截图项，右侧显示 JPEG](images/z7ii-screen-capture-setup.jpg) | ![截图格式页面，JPEG 已勾选，BMP 未勾选，下方为保存](images/z7ii-screen-capture-formats.jpg) |

在菜单、实时取景或回放界面按一下已分配的按键。v0.38.0 起，上、下、左、右和 OK 也可用于照片实时取景截图。实时取景截图包含取景画面、界面信息和屏幕上可见的识别框。开启[数码增距](digital-teleconverter.md)时，截图同样显示放大后的画面。回放截图包含当前显示的照片、信息文字和图标。拍摄或录像期间暂停截图。 [照片 f2 按钮自定义](f2-custom-controls.md#v0380)

两种格式都保存到加载 `Z72APP.BIN` 的卡。

- JPEG 使用原厂照片编号，保存到 `DCIM`，可以在机内回放和放大。背屏截图的 JPEG 主图为 2160 × 1440。
- BMP 保留 720 × 480 的背屏分辨率。exFAT 保存到 `EXTENSIONS/SHOTS/`，FAT32 保存到 `Z72EXT/SHOTS/`。文件从 `Z72S0001.BMP` 开始编号，已有文件会被跳过。

照片和视频共用 `SHOTFMT.CFG` 中的格式设置。按键分配分别保存在同卡配置目录中的 `SHOTKEY.CFG`（照片）和 `G2AF.CFG`（视频）。

若截图失败，可在「设定菜单 → 导出日志」导出卡上的 `Z72DGnnn.LOG`，其中的 `[screenshots]` 段记录截图状态和最近一次写卡结果。

截图功能源自 tylermcm 的贡献。 [PR #13](https://github.com/JKWTCN/z7ii-extensions/pull/13)

## English

For movie standby and menu captures, assign **Screen capture** to Fn1, Fn2, AF-ON or the sub-selector center in [g2 Custom controls](g2-custom-controls.md#english). Other assignable buttons capture in standby and keep their normal menu actions. Recording and movie playback suspend capture. Standby captures support Open Gate, subject and eye boxes, and the outer frame of Wide-area L and C1/C2. The [comparison](#movie-capture) shows the missing frame in an earlier build and the corrected result.

In photo mode, open **Custom Settings Menu → f2 Custom controls**. Choose Fn1, Fn2, AF-ON, the sub-selector center, or the movie-record button, then select **Screen capture** under **Press**. Press **OK** to save and return to the f2 overview. The feature starts with no button assigned. Select **None** or assign another function to remove the binding.

In **Setup Menu → Screen capture**, select your output formats. JPEG is selected by default. Select JPEG, BMP, or both, then choose **Save** to apply the selection. Going back discards pending changes. The Setup Menu shows the current format and displays `--` when both are selected.

Press the assigned button once in a menu, live view, or playback. Starting in v0.38.0, the four multi-selector directions and OK can also capture the screen in photo live view. Live view captures the preview, on-screen information, and visible subject-detection boxes. With the [Digital teleconverter](digital-teleconverter.md#english) on, the capture shows the enlarged picture as well. Playback captures the displayed photo, information overlay, and icons. Capture is suspended during shooting or movie recording. [Photo f2 Custom controls](f2-custom-controls.md#v0380)

Both formats go to the card that loaded `Z72APP.BIN`.

- JPEG uses the native photo numbering in `DCIM` and can be viewed and zoomed in camera. Rear-monitor JPEGs have a 2160 × 1440 main image.
- BMP keeps the 720 × 480 rear-monitor resolution. The folder is `EXTENSIONS/SHOTS/` on exFAT or `Z72EXT/SHOTS/` on FAT32. Numbering starts at `Z72S0001.BMP` and skips existing files.

Both modes use `SHOTFMT.CFG` for the format. Photo assignments use `SHOTKEY.CFG` and movie assignments use `G2AF.CFG` on the same card.

If capture fails, use **Setup Menu → Export log**. The `[screenshots]` section of `Z72DGnnn.LOG` records the capture status and most recent write result.

Based on tylermcm’s contribution. [PR #13](https://github.com/JKWTCN/z7ii-extensions/pull/13)

## 版本更新 / Version history

### v0.46.0

- 新增视频 g2 待机和菜单截图。截图工作缓冲全部使用主核独立内存。Z 7 II 实机验证通过，截图不再花屏卡死。
- Added g2 capture for movie standby and menus. All capture buffers now use private memory on the main processor. On-camera testing confirmed that capture completed without display corruption or a freeze.

### v0.43.0

- 实时取景截图保留同时显示的多个主体框。切换箭头所在图层如果在采样时刷新，截图仍可保存取景画面和识别框。 [实机截图](subject-af-multiple-boxes.md#实机截图)
- Live-view captures preserve multiple subject detection boxes. If the arrow layer changes during capture, the preview and focus boxes can still be saved. [On-camera screenshots](subject-af-multiple-boxes.md#实机截图)

### v0.37.0

- 修复组合模块开机后首次截图可能无响应，以及菜单和照片回放截图失败或带有取景残留对焦框的问题。取景截图保留可见的主体识别框及其颜色，回放截图包含当前显示的照片。已在 Z 7 II 实机验证开机后首次按 Fn1、取景黄色识别框、菜单和照片回放截图。
- Fixed a possible lack of response on the first capture after startup with the combined module, along with failures or stale live-view focus boxes in menu and photo playback captures. Live-view captures preserve visible subject detection boxes and their colors. Photo playback captures include the displayed photo. Verified the first Fn1 capture after startup, yellow live-view boxes, and menu and photo playback captures on a Z 7 II.

### v0.34.0

- 新增屏幕截图。可在照片 f2 自定义控制中分配按键，并在设定菜单中选择 JPEG、BMP 或同时保存两种格式。
- Added screen capture. Assign a button in photo f2 Custom controls and choose JPEG, BMP, or both in the Setup Menu.
