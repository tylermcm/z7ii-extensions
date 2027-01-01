# 功能开关 / Feature modules

[简体中文](#简体中文) · [English](#english) · [实机截图 / Screenshots](#实机截图--on-camera-screenshots)

## 简体中文

从 v0.49.0 起，可以在「设定菜单 → 功能开关」选择相机下次启动时加载哪些扩展。发布版的 62 项开关默认开启。

「自动识别 AF」可用时，照片和视频拍摄菜单中的「自动主体识别」仍需分别开启。 [自动主体识别](auto-subject-detection.md)

[C 连拍](c-series.md)需要「释放模式」和「Open Gate」两项。加载这两项后，仍需在照片拍摄菜单单独开启「C 连拍」，默认关闭。

[H+ 提速](hplus.md)沿用原「电子快门 H+ 提速」的模块开关。加载该模块后，在照片拍摄菜单中分别设置机械、电子前帘和静音电子快门的提速开关。

1. 进入「功能列表」，选中功能后按 **OK** 勾选或取消勾选。保存成功后，复选框显示下次启动的选择。也可以在上一级用「开启全部」或「关闭全部」批量设置。
2. 等待相机写卡结束，关机并取出电池，再装回电池并开机，使选择生效。

如果某项扩展出现卡死、异常退出或影响拍摄等严重问题，可以先取消勾选该功能，拔插电池后用相同操作复查。怀疑多个功能时，可以先「关闭全部」，再分批开启以缩小范围。「功能开关」「自定义固件版本」和「导出日志」在全部关闭后仍可使用。

「功能列表」的勾选配置保存在实际加载模块的卡上。exFAT 使用 `EXTENSIONS/MODULES.CFG`，FAT32 使用 `Z72EXT/MODULES.CFG`。停用的扩展会保留自己的设置文件，重新开启时继续使用。停用的扩展在菜单中没有位置，自定义设定中排在其后的编号依次前移，见[菜单位置与编号](native-menu-placement.md#upstream-v0490-merge-2027-01-01)。追焦优化需要 Bird AF 或 Aircraft AF 至少开启一项。

## English

Starting with v0.49.0, open **Setup Menu → Feature modules** to choose which extensions the camera loads at its next startup. All 62 switches in the release build are enabled by default.

When the Auto detection AF module is available, turn on **Auto subject detection** separately in the Photo shooting or Video recording menu. [Auto subject detection](auto-subject-detection.md#english)

[C-series bursts](c-series.md#english) require both **Release mode** and **Open Gate**. The separate switch in the photo shooting menu is off by default.

[H+ speed boost](hplus.md#english) keeps the previous Electronic shutter H+ module selection. Once the module is loaded, the photo shooting menu provides individual switches for mechanical, electronic front-curtain and silent shooting.

1. Open **Feature list**, highlight a feature, and press **OK** to check or uncheck it. After saving, the checkbox shows the choice for the next startup. Use **Enable all** or **Disable all** on the previous screen to set all switches at once.
2. Wait for card activity to finish, turn the camera off, remove and reinsert the battery, then power on to apply the choices.

If an extension causes a freeze, a crash, or another serious problem during shooting, uncheck that feature, reinsert the battery, and repeat the same operation. If several features could be involved, use **Disable all**, then re-enable them in groups to narrow down the cause. **Feature modules**, **Custom firmware version**, and **Export log** are available with all switches off.

The feature list is saved on the card that loaded the module, in `EXTENSIONS/MODULES.CFG` on exFAT or `Z72EXT/MODULES.CFG` on FAT32. Disabled extensions keep their own settings and reuse them when enabled. They have no menu row, and the codes after them in Custom Settings close up. [Menu locations and codes](native-menu-placement.md#upstream-v0490-merge-2027-01-01) AF-C tracking optimization requires Bird AF or Aircraft AF.

## 实机截图 / On-camera screenshots

<table>
  <tr>
    <td><a href="images/feature-modules/setup-menu.png"><img src="images/feature-modules/setup-menu.png" alt="设定菜单中的功能开关 / Feature modules in the Setup Menu" width="420"></a></td>
    <td><a href="images/feature-modules/feature-modules.png"><img src="images/feature-modules/feature-modules.png" alt="开启全部、关闭全部和功能列表 / Enable all, Disable all, and Feature list" width="420"></a></td>
  </tr>
  <tr>
    <td><a href="images/feature-modules/feature-list-01.png"><img src="images/feature-modules/feature-list-01.png" alt="功能列表从电子快门 H+ 提速到快门声音 / Feature list from Electronic shutter H+ to Shutter sound" width="420"></a></td>
    <td><a href="images/feature-modules/feature-list-02.png"><img src="images/feature-modules/feature-list-02.png" alt="功能列表从星光视图到 XPAN 与照片裁切 / Feature list from Starlight view to XPAN and photo crop" width="420"></a></td>
  </tr>
  <tr>
    <td><a href="images/feature-modules/feature-list-03.png"><img src="images/feature-modules/feature-list-03.png" alt="功能列表从数码增距镜到主体识别防遮挡 / Feature list from Digital teleconverter to Subject occlusion guard" width="420"></a></td>
    <td><a href="images/feature-modules/feature-list.png"><img src="images/feature-modules/feature-list.png" alt="功能列表中 f2 自定义控制和截屏已勾选 / f2 controls and Screenshots are checked" width="420"></a></td>
  </tr>
  <tr>
    <td><a href="images/feature-modules/feature-list-05.png"><img src="images/feature-modules/feature-list-05.png" alt="功能列表从 Bird AF 到 Open Gate / Feature list from Bird AF to Open Gate" width="420"></a></td>
    <td><a href="images/feature-modules/feature-list-06.png"><img src="images/feature-modules/feature-list-06.png" alt="功能列表从 RAW 视频到倒置回放 / Feature list from RAW video to Rotate inverted" width="420"></a></td>
  </tr>
  <tr>
    <td><a href="images/feature-modules/feature-list-07.png"><img src="images/feature-modules/feature-list-07.png" alt="功能列表从按条件播放到菜单滚动 / Feature list from Filtered playback to Menu scrolling" width="420"></a></td>
    <td><a href="images/feature-modules/feature-list-08.png"><img src="images/feature-modules/feature-list-08.png" alt="功能列表从 Wi-Fi 设定到浏览器相册 / Feature list from Wi-Fi settings to Browser gallery" width="420"></a></td>
  </tr>
</table>
