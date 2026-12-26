# 数码增距 / Digital teleconverter

> 测试中。已在 Z 7II 实机确认（v0.44.0 之前的测试版）：后背屏和取景器都会放大取景，1.4x、2.0x 和关闭之间切换流畅，没有卡顿，控件不闪烁，对焦框位置正确，无底色的状态图标和 f2 图标正常。待机后保留倍率、保存 JPEG 的照片的回放预览裁切、进入回放时的画面切换和取景器图标的新位置尚未经过实机验证。 In testing. Confirmed on a Z 7II, in a test build from before v0.44.0: the rear screen and the viewfinder enlarge live view, switching between Off, 1.4x, and 2.0x is smooth, without lag or blinking controls, the focus box is in the right place, and the status icon and the f2 pictures appear as intended. Keeping the factor through standby, cropped playback previews for photos with a JPEG, the change to playback, and the icon's new place in the viewfinder have not been tested on a camera yet.

**照片拍摄菜单 → 数码增距**可选**关闭、1.4x、2.0x**，把照片裁切到画面中央，视角接近使用更长焦距的镜头。

- **这是裁切**，不会增加细节，也不会像光学增距镜那样损失光圈。倍率以当前「选择影像区域」为基准，因此可以与 DX 叠加。
- **JPEG** 直接按裁切后的尺寸保存。**NEF（RAW）**保留全部像素，并写入可在 Lightroom 中取消的裁切框。
- **实时取景**：后背屏和取景器直接放大显示会被记录的范围，边缘可能留有很窄的黑边。显示范围与照片相差不超过约 3%。放大显示（放大镜）和菜单中的画面不带数码增距。无法放大时，则用遮幅标出该范围，画面本身不放大。放大只影响显示，不影响照片。进入回放时，照片出现前可能短暂显示未放大的完整画面。遮幅在图像尺寸为 L 且影像区域受支持时与裁切一致。为避免影响缓存中尚未处理的照片，倍率在最后一张照片处理完约 2 秒后切换，取景和图标随之改变。请等取景改变后再拍摄。
- **状态图标**：开启后显示 **TC 1.4** 或 **TC 2.0**，表示当前生效的倍率。后背屏上位于画面左侧，取景器中位于画面上方的黑边内、电池图标右侧，切换 DISP 页面时位置不变（取景器的新位置尚未经过实机验证）。相机在该处显示自己的即时取景预览指示时（自定义设定 d9），图标改到电池图标左侧。影像区域为 1:1 或 5:4 时不裁切，图标也不显示。图像尺寸为 M 或 S 时图标仍会显示，但 JPEG 不会被裁切。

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

无需按住。1.4x 开启时按下 2.0x 键会直接切换到 2.0x，反之亦然。按键选择的倍率在相机待机后唤醒或关机再开机时都会保留（测试中），直到在菜单中另选倍率，或将模式拨盘转到 U1、U2、U3 或从这些档位转出为止。转动拨盘后恢复该档位保存的倍率。

最后一次按键约半秒后，倍率写入模块加载卡上的 `TELELAST.CFG`。正在拍摄或写入照片时，会等照片处理完约 2 秒后再写。如果在写入之前关机，或打开回放、菜单后相机直接进入待机，下次启动时使用之前的倍率。存储卡已满或被锁定时无法保留，按键仍可正常切换。「保存用户设定」保存的是菜单中选择的倍率，不包括用按键开启的倍率。

## 使用条件

- 宿主固件 `1.70-r5`，以及同一张卡上配对的 `Z72APP.BIN` 和 `Z72SLV.BIN`。更新时请同时替换两个文件，否则数码增距、图片裁切、3D LUT、胶片模拟和柔光都不会生效。此时菜单仍可能显示 1.4x 或 2.0x，但取景既不放大，也没有数码增距遮幅。旧宿主不显示此菜单和按键功能。
- 图像尺寸 **L**，影像区域 **FX、DX 或 16:9**。JPEG 和 NEF 的图像尺寸是两项设置，请都设为 L，否则同一张照片可能只有一个文件被裁切。选择 M 或 S 时取景仍会放大，但 JPEG 不会被裁切，保留整个画面。选择 1:1 或 5:4 时不裁切，也没有数码增距遮幅，已选的取景区域遮幅会继续显示。
- 对焦点和测光仍使用整个影像区域。放大后，会被记录范围以外的对焦点看不到，请选择画面内的对焦点。触摸对焦和触摸快门尚未跟随放大后的画面，会对焦到别的位置，请改用副选择器或多重选择器选择对焦点。
- 开启时会暂时取代[取景区域](viewfinder-area.md)的画幅，关闭后恢复。
- 像素变化拍摄的机内合成始终使用完整画幅，8 张和 32 张系列的 NEF 不带裁切框。
- **机内回放**：全屏和缩略图显示的是照片内嵌的小预览。相机生成预览时，数码增距会把保留的范围放大到预览的原尺寸，因此新拍的照片回放时即为裁切后的画面。2.0x 的预览会稍软。实机日志显示，只拍 RAW 时预览已裁切。此前的测试版中，RAW+JPEG 照片的预览没有裁切，现已修改，RAW+JPEG 和只拍 JPEG 均尚未经过实机验证。
  - 放大查看 NEF 时，相机改用内嵌的全尺寸 JPEG，仍显示未裁切的整个画面。JPEG 文件放大后显示裁切后的照片。
  - 回放中的对焦点标记仍按整个画面定位，可能对不上裁切后的画面。
  - 保存 JPEG 时，预览以 JPEG 的图像尺寸为准：为 M 或 S 时预览显示整个画面，即使同时保存的 NEF 为 L。更改 JPEG 尺寸后的头一两张照片，预览可能仍不对应。此前拍摄的照片，预览保持不变。8 张和 32 张像素变化系列的预览会裁切，但其 NEF 不带裁切框。
- DX 的 RAW 尺寸没有公开样片可核对。如果尺寸与预期不符，NEF 将不写入裁切框，照片本身不受影响。

菜单中的倍率保存在 `TELECONV.CFG`，按键分配保存在 `TELEKEYS.CFG`，最近用按键选择的倍率保存在 `TELELAST.CFG`。

## English

**Photo Shooting Menu → Digital teleconverter** offers **Off, 1.4x, and 2.0x**. It crops photos to the center of the frame for the angle of view of a longer lens.

- **It is a crop.** It adds no detail, and unlike an optical teleconverter it costs no light. The factor multiplies the current **Choose image area** setting, so it can be combined with DX.
- **JPEG** pictures are saved at the cropped size. **NEF (RAW)** pictures keep every pixel and carry a crop you can undo in Lightroom.
- **Live view:** The rear screen and the viewfinder show the recorded area enlarged, sometimes with a very thin black border. What you see is within about 3 percent of what the photo keeps. The magnifier and menus show the picture without the teleconverter. When enlarging is not possible, a dark frame marks the recorded area instead. Enlarging changes only the display, never the photo. When you start playback, the whole picture can show for a moment before the photo appears. At image size Large, the frame matches the recorded crop. To protect photos still being processed, the factor changes about 2 seconds after the last photo is finished. Live view and the icon change with it. Wait for that before you shoot.
- **Status icon:** **TC 1.4** or **TC 2.0** shows the factor in use. On the rear screen it appears at the left edge. In the viewfinder it is in the black bar above the picture, to the right of the battery, on every DISP page (the new viewfinder position has not been tested on a camera yet). While the camera shows its own live view preview indicator there (Custom Setting d9), the icon moves to the left of the battery. It is hidden with image area 1:1 or 5:4, where nothing is cropped. At image size M or S it still appears, although JPEGs are not cropped.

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

Nothing needs to be held. With 1.4x on, the 2.0x button switches straight to 2.0x, and the other way around. A factor chosen with a button stays on when the camera wakes from standby or is turned off and on again (in testing). It ends when you choose a factor in the menu, or turn the mode dial to or from U1, U2, or U3. Turning the dial brings back the factor saved for that position.

About half a second after the last press, the factor is written to `TELELAST.CFG` on the card that loaded the module. While a photo is being taken or written, this waits until about 2 seconds after it is finished. If you turn the camera off before that, or it goes to standby from playback or a menu, the next start uses the earlier factor. A full or locked card cannot keep the factor, but the buttons still work. **Save user settings** stores the factor chosen in the menu, not one switched on with a button.

### Requirements and limits

- Host firmware `1.70-r5`, with matching `Z72APP.BIN` and `Z72SLV.BIN` on the same card. Replace both files together when updating. With a mismatched pair, the teleconverter, Image crop, 3D LUTs, Film simulation, and Soft glow do not take effect. The menu can still show 1.4x or 2.0x, but live view is neither enlarged nor framed. Older hosts do not show the menu item or the button functions.
- Image size **Large** with image area **FX, DX, or 16:9**. JPEG and NEF (RAW) image size are separate settings. Set both to Large, or only one file of a pair may be cropped. At size M or S live view is still enlarged, but JPEGs are not cropped and keep the whole picture. With 1:1 or 5:4 nothing is cropped and there is no teleconverter frame. A selected Viewfinder area stays visible.
- Focus points and metering still cover the whole image area. With live view enlarged, points outside the recorded area cannot be seen, so choose one inside the picture. Touch AF and the touch shutter do not follow the enlarged picture yet and focus somewhere else. Choose the focus point with the sub-selector or the multi selector.
- While it is on, it replaces the [Viewfinder area](viewfinder-area.md#english) shape, which returns when you turn it off.
- In-camera pixel shift merges use the full image size, and NEFs from 8- and 32-shot series carry no crop.
- **Camera playback:** the full screen and thumbnail views show small previews stored in the photo. While the camera makes them, the teleconverter enlarges the part it keeps to the size of the preview, so new photos play back cropped. Previews at 2.0x look slightly soft. A camera log shows that the previews of RAW-only photos were cropped while the camera encoded them. In the earlier test build, the previews of RAW+JPEG photos were not cropped. That has been changed, but neither RAW+JPEG nor JPEG-only photos have been tested on a camera since.
  - Zooming in on a NEF switches to its full-size embedded JPEG, which still shows the whole, uncropped picture. A JPEG file zooms in to the cropped photo.
  - Focus point marks in playback still refer to the whole picture and may not match the cropped one.
  - When a JPEG is saved, the previews follow its image size. At M or S they show the whole picture, even if the NEF saved with it is Large. The first one or two photos after a change of the JPEG size may still have previews that do not match. Photos taken earlier keep their previews. Previews from 8- and 32-shot pixel shift series are cropped, although those NEFs carry no crop.
- No public DX sample was available to confirm the DX RAW dimensions. If they differ from what is expected, the NEF is saved without the crop tag, and the picture itself is unaffected.

The factor from the menu is saved in `TELECONV.CFG`, the button assignments in `TELEKEYS.CFG`, and the last factor chosen with a button in `TELELAST.CFG`.

## Tests

`tests/live_zoom/run_live_zoom.py` runs the enlarged live view on simulated displays. The main one behaves like the display in a camera log. The others drop or delay pictures in different ways, because the log does not show how the camera does it. By the log, the viewfinder must have used the display registers of the rear screen. `--split` gives each display its own. The camera runs its GUI task only every 100 to 250 ms, so some cases do the same. `--matrix` checks all rules and `--random 1` runs random sessions. `--changes` looks at every refresh while the enlarged view ends or changes: the cropped frame must never show in its own small size. One rule is left out of that, because the log contradicts it. `tests/test_digital_teleconverter.py` runs the compiled ARM code in Unicorn: crop windows, the JPEG encoder request, the RAW crop tag, button toggles, the factor after standby with a simulated card, the live view frame, and full redraws of the controls. `tests/test_preview_crop.py` runs the crop of the playback previews for both processors, with made-up pictures and stand-ins for the camera's encoders. It takes photos with the JPEG made before or after the previews, because the order in the camera is not known. `tools/make_teleconverter_icons.py --check` compares the icons with their drawings. The tests need clang, lld, and `pip install unicorn numpy`.

The exported camera log has a `preview_crop` section with the photos of each processor (`main_`, `companion_`), counted while the teleconverter was on. The first lines describe the last photo. `result` is 1 if its previews were cropped, 2 to 4 if the photo, its size, or its previews were not as expected, 5 if memory was short, 6 if another photo was in work, 7 if nothing is cropped at its image area, and 8 if its RAW gets no crop and no JPEG is known. `total_1` to `total_8` count the photos with each result. `picture` and `size_` hold the height in the upper and the width in the lower 16 bits. `ms` is the time the crop added.

`step` lists the last eight calls of each processor in the order they began, as eight hexadecimal numbers. A call is either the main JPEG of a photo or its previews.

| Number | Content |
| --- | --- |
| 1 | Digits 1 to 4: duration in ms. Digit 5: 1 main JPEG, 2 previews of a photo without a JPEG, 3 previews of a photo with one. Digit 6, previews only: 0 size not known, 1 from the JPEG of the same photo, 2 from the main picture, 3 from the last JPEG with the same settings. Digits 7 and 8: `result`. For a main JPEG, 1 means that the file has the cropped size, 3 that it was saved whole, and 2 that the request was not as expected. |
| 2 | Start in ms, on the clock of that processor |
| 3, 4 | Addresses of the photo's context and settings |
| 5 | Time of the photo: second, minute, and hour in the last six digits |
| 6 | Word at settings +0x2858, probably the exposure number |
| 7 | Address of the main picture description, 0 if there is none |
| 8 | Size of the main picture, 0 if it is not known |

`format` holds the 32 bytes at settings +0x200 and is printed again only when they change. The image area is in the last two digits of the first number. To find the quality and size settings, compare photos taken with different ones.
