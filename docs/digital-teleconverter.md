# 数码增距 / Digital teleconverter

> 测试中。放大取景由相机的显示电路完成，已在 Z 7II 的后背屏上确认：1.4x、2.0x 和关闭之间切换流畅，没有卡顿，控件不再闪烁，并显示状态图标。取景器当时没有放大画面，修正后的版本、无底色的状态图标和 f2 图标尚未经过实机验证。 In testing. The camera's display circuit enlarges live view. On the rear screen of a Z 7II, switching between Off, 1.4x, and 2.0x was smooth, without lag or blinking controls, and the status icon appeared. The viewfinder did not enlarge the picture in that test. Its fix, the status icon without a background, and the f2 pictures have not been tested on a camera yet.

**照片拍摄菜单 → 数码增距**可选**关闭、1.4x、2.0x**，把照片裁切到画面中央，视角接近使用更长焦距的镜头。

- **这是裁切**，不会增加细节，也不会像光学增距镜那样损失光圈。倍率以当前「选择影像区域」为基准，因此可以与 DX 叠加。
- **JPEG** 直接按裁切后的尺寸保存。**NEF（RAW）**保留全部像素，并写入可在 Lightroom 中取消的裁切框。
- **实时取景**：后背屏和取景器直接放大显示会被记录的范围，边缘可能留有很窄的黑边（测试中）。显示范围与照片相差不超过约 3%。放大显示（放大镜）和菜单中的画面不带数码增距。无法放大时，则用遮幅标出该范围，画面本身不放大。放大只影响显示，不影响照片。遮幅在图像尺寸为 L 且影像区域受支持时与裁切一致。为避免影响缓存中尚未处理的照片，倍率在最后一张照片处理完约 2 秒后切换，取景和图标随之改变。请等取景改变后再拍摄。
- **状态图标**：开启后，后背屏和取景器左侧显示 **TC 1.4** 或 **TC 2.0**，表示当前生效的倍率。影像区域为 1:1 或 5:4 时不裁切，图标也不显示。图像尺寸为 M 或 S 时图标仍会显示，但 JPEG 不会被裁切。

| 影像区域 | 1.4x | 2.0x |
| --- | --- | --- |
| FX | 5952 × 3968（2360 万） | 4032 × 2688（1080 万） |
| 16:9 | 5952 × 3344（1990 万） | 4032 × 2264（910 万） |
| DX | 3872 × 2576（1000 万），约为 FX 的 2.1 倍 | 2720 × 1808（490 万），约为 FX 的 3 倍 |

## 按键切换

在**自定设定菜单 → f2 自定义控制**中选择 Fn1、Fn2 或其他按键，然后在「按下」中选择：

| 功能 | 按一次 | 再按一次 |
| --- | --- | --- |
| **数码增距 1.4x** | 开启 1.4x | 关闭 |
| **数码增距 2.0x** | 开启 2.0x | 关闭 |
| **数码增距 切换** | 关闭 → 1.4x → 2.0x → 关闭 | 下一档 |

「f2 自定义控制」一览中，这些功能分别显示为 **TC1.4**、**TC2.0** 和带循环箭头的 **TC**。

无需按住。1.4x 开启时按下 2.0x 键会直接切换到 2.0x，反之亦然。按键选择的倍率不写入存储卡，保持到关机，或将模式拨盘转到 U1、U2、U3 或从这些档位转出为止。菜单中保存的倍率会在下次开机时恢复。「保存用户设定」保存的是菜单中选择的倍率，不包括用按键开启的倍率。

## 使用条件

- 宿主固件 `1.70-r5`，以及同一张卡上配对的 `Z72APP.BIN` 和 `Z72SLV.BIN`。更新时请同时替换两个文件，否则数码增距、图片裁切、3D LUT、胶片模拟和柔光都不会生效。此时菜单仍可能显示 1.4x 或 2.0x，但取景既不放大，也没有数码增距遮幅。旧宿主不显示此菜单和按键功能。
- 图像尺寸 **L**，影像区域 **FX、DX 或 16:9**。JPEG 和 NEF 的图像尺寸是两项设置，请都设为 L，否则同一张照片可能只有一个文件被裁切。选择 M 或 S 时取景仍会放大，但 JPEG 不会被裁切，保留整个画面。选择 1:1 或 5:4 时不裁切，也没有数码增距遮幅，已选的取景区域遮幅会继续显示。
- 对焦点和测光仍使用整个影像区域。放大后，会被记录范围以外的对焦点看不到，请选择画面内的对焦点。触摸对焦和触摸快门尚未跟随放大后的画面，会对焦到别的位置，请改用副选择器或多重选择器选择对焦点。
- 开启时会暂时取代[取景区域](viewfinder-area.md)的画幅，关闭后恢复。
- 像素变化拍摄的机内合成始终使用完整画幅，8 张和 32 张系列的 NEF 不带裁切框。
- 机内回放可能先显示未裁切的内嵌预览，放大后显示裁切后的 JPEG。
- DX 的 RAW 尺寸没有公开样片可核对。如果尺寸与预期不符，NEF 将不写入裁切框，照片本身不受影响。

设置保存在 `TELECONV.CFG`，按键保存在 `TELEKEYS.CFG`。

## English

**Photo Shooting Menu → Digital teleconverter** offers **Off, 1.4x, and 2.0x**. It crops photos to the center of the frame for the angle of view of a longer lens.

- **It is a crop.** It adds no detail, and unlike an optical teleconverter it costs no light. The factor multiplies the current **Choose image area** setting, so it can be combined with DX.
- **JPEG** pictures are saved at the cropped size. **NEF (RAW)** pictures keep every pixel and carry a crop you can undo in Lightroom.
- **Live view:** The rear screen and the viewfinder show the recorded area enlarged, sometimes with a very thin black border (in testing). What you see is within about 3 percent of what the photo keeps. The magnifier and menus show the picture without the teleconverter. When enlarging is not possible, a dark frame marks the recorded area instead. Enlarging changes only the display, never the photo. At image size Large, the frame matches the recorded crop. To protect photos still being processed, the factor changes about 2 seconds after the last photo is finished. Live view and the icon change with it. Wait for that before you shoot.
- **Status icon:** **TC 1.4** or **TC 2.0** appears at the left edge of the rear screen and of the viewfinder. It shows the factor in use. It is hidden with image area 1:1 or 5:4, where nothing is cropped. At image size M or S it still appears, although JPEGs are not cropped.

| Image area | 1.4x | 2.0x |
| --- | --- | --- |
| FX | 5952 × 3968 (23.6 MP) | 4032 × 2688 (10.8 MP) |
| 16:9 | 5952 × 3344 (19.9 MP) | 4032 × 2264 (9.1 MP) |
| DX | 3872 × 2576 (10.0 MP), about 2.1x compared with FX | 2720 × 1808 (4.9 MP), about 3x compared with FX |

### Switching with a button

In **Custom Settings Menu → f2 Custom controls**, pick Fn1, Fn2, or another button, then choose one of these under **Press**:

| Function | First press | Next press |
| --- | --- | --- |
| **Teleconverter 1.4x** | 1.4x on | Off |
| **Teleconverter 2.0x** | 2.0x on | Off |
| **Teleconverter cycle** | Off → 1.4x → 2.0x → Off | Next step |

In the f2 overview, they are shown as **TC1.4**, **TC2.0**, and **TC** with two circling arrows.

Nothing needs to be held. With 1.4x on, the 2.0x button switches straight to 2.0x, and the other way around. A factor chosen with a button is not written to the card. It lasts until the camera is turned off, or until you turn the mode dial to or from U1, U2, or U3. The factor saved in the menu returns at the next power-on. **Save user settings** stores the factor chosen in the menu, not one switched on with a button.

### Requirements and limits

- Host firmware `1.70-r5`, with matching `Z72APP.BIN` and `Z72SLV.BIN` on the same card. Replace both files together when updating. With a mismatched pair, the teleconverter, Image crop, 3D LUTs, Film simulation, and Soft glow do not take effect. The menu can still show 1.4x or 2.0x, but live view is neither enlarged nor framed. Older hosts do not show the menu item or the button functions.
- Image size **Large** with image area **FX, DX, or 16:9**. JPEG and NEF (RAW) image size are separate settings. Set both to Large, or only one file of a pair may be cropped. At size M or S live view is still enlarged, but JPEGs are not cropped and keep the whole picture. With 1:1 or 5:4 nothing is cropped and there is no teleconverter frame. A selected Viewfinder area stays visible.
- Focus points and metering still cover the whole image area. With live view enlarged, points outside the recorded area cannot be seen, so choose one inside the picture. Touch AF and the touch shutter do not follow the enlarged picture yet and focus somewhere else. Choose the focus point with the sub-selector or the multi selector.
- While it is on, it replaces the [Viewfinder area](viewfinder-area.md#english) shape, which returns when you turn it off.
- In-camera pixel shift merges use the full image size, and NEFs from 8- and 32-shot series carry no crop.
- Camera playback may first show the uncropped embedded preview. Zoom in to see the cropped JPEG.
- No public DX sample was available to confirm the DX RAW dimensions. If they differ from what is expected, the NEF is saved without the crop tag, and the picture itself is unaffected.

Settings are saved in `TELECONV.CFG` and buttons in `TELEKEYS.CFG`.

## Tests

`tests/live_zoom/run_live_zoom.py` runs the enlarged live view on simulated displays. The main one behaves like the display in a camera log. The others drop or delay pictures in different ways, because the log does not show how the camera does it. By the log, the viewfinder must have used the display registers of the rear screen. `--split` gives each display its own. The camera runs its GUI task only every 100 to 250 ms, so some cases do the same. `--matrix` checks all rules and `--random 1` runs random sessions. `tests/test_digital_teleconverter.py` runs the compiled ARM code in Unicorn: crop windows, the JPEG encoder request, the RAW crop tag, button toggles, the live view frame, and full redraws of the controls. `tools/make_teleconverter_icons.py --check` compares the icons with their drawings. The tests need clang, lld, and `pip install unicorn numpy`.
