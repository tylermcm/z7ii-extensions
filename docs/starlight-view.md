# 星光视图

在「自定义设定菜单 → d11 星光视图」中选择 ON 或 OFF，按 OK 保存。首次使用时为 OFF。打开后，相机会在照片实时取景中提亮暗部，方便暗光构图。画面越暗，提亮越明显，高光处的变化较小。

可在相同构图和曝光下切换 ON 和 OFF，返回取景后比较暗部。如果刚切换时效果不明显，可以进一次菜单再返回取景，等相机刷新画面。使用 Flexible Color 时，星光视图在优化校准处理完成后应用到取景画面。

开关保存在实际加载 `Z72APP.BIN` 的卡上。exFAT 使用 `EXTENSIONS/STARLITE.CFG`，FAT32 使用 `Z72EXT/STARLITE.CFG`。如需排查，可在「设定菜单 → 导出日志」查看 `[starlight]` 段。

本分支按尼康 Z 8／Z 9 的位置，把星光视图放在 d「拍摄／显示」组「将设定应用于即时取景」之后（d11），「重设自定义设定」会将其关闭。上游版本位于照片拍摄菜单。

星光视图源自 tylermcm 的贡献。 [PR #12](https://github.com/JKWTCN/z7ii-extensions/pull/12)

## 实机截图 / On-camera screenshots

![照片拍摄菜单中星光视图设为 ON / Starlight view set to ON in the Photo Shooting Menu](images/z7ii-starlight-view-menu.png)

两张取景截图均为 1/20 秒、f/2.8、ISO 64。 / Both previews use 1/20 s, f/2.8, and ISO 64.

| 暗部较暗 / Dark preview | 暗部提亮 / Brightened preview |
| --- | --- |
| ![未提亮的暗光取景画面 / Dark live-view image](images/z7ii-starlight-view-dark-preview.png) | ![暗部提亮后，桌面和窗边的细节更清楚 / Brightened live view showing more detail around the table and window](images/z7ii-starlight-view-brightened-preview.png) |

## English

In the **Custom Settings Menu**, open **d11 Starlight view**, select **ON** or **OFF**, and press **OK** to save. It starts off. When enabled, it lifts shadows in photo live view to help you frame in low light. The effect is stronger in shadows and weaker in highlights.

Keep framing and exposure fixed, then return to live view after each change to compare the shadows. If the change is subtle at first, open the menu and return to live view to let the camera refresh the display. With Flexible Color enabled, Starlight view is applied to the preview after Picture Control processing.

The setting is stored on the card that loaded `Z72APP.BIN`, in `EXTENSIONS/STARLITE.CFG` on exFAT or `Z72EXT/STARLITE.CFG` on FAT32. The `[starlight]` section under **Setup Menu → Export log** records the activation and refresh status.

This fork places Starlight view where Nikon's Z 8 and Z 9 have it: in the d group after **Apply settings to live view** (d11 here). **Reset custom settings** turns it off. Upstream keeps it in the Photo Shooting Menu.

Based on tylermcm’s contribution. [PR #12](https://github.com/JKWTCN/z7ii-extensions/pull/12)
