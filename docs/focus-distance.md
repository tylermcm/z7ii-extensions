# 手动对焦距离 / Manual focus distance

## 使用方法

转动兼容电子 Z 镜头的对焦环。照片或视频取景中，原厂对焦距离条出现时，上方会显示从机身焦平面到对焦位置的估算距离，例如 `0.44 m`。镜头报告无限远时显示 `∞`。读数随镜头更新，并与原厂距离条同时消失。安装 v0.39.0 组合模块后自动生效。

在后屏启用「自动旋转信息显示」后，两侧竖拍时，距离条和读数会一起转正。读数取自镜头报告，收到有效距离值时才显示。

Z 7II 实机已验证照片 MF 下米数与 `∞` 的切换和超时清除，以及 AF-S、AF-C 转环时的读数、后屏两侧竖拍和横竖切换。横竖切换时未观察到残影。

## English

Turn the focus ring on a compatible electronic Z lens. Whenever the camera shows its focus distance scale in photo or movie live view, the extension displays the estimated distance from the camera’s focal plane to the focus position, such as `0.44 m`. It displays `∞` when the lens reports infinity. The readout updates with the lens and disappears with the scale. It is active by default in v0.39.0.

With **Auto rotate info display** enabled, the scale and readout rotate together in either portrait orientation on the rear monitor. The readout appears when the lens supplies a valid live distance value.

On-camera testing on a Z 7II verified switching between meters and `∞` and clearing the readout after the scale times out in photo MF. It also verified focus-ring updates in AF-S and AF-C, both rear-monitor portrait orientations, and switching between portrait and landscape without residual graphics.

## 实机截图 / Camera screenshots

横拍 MF 显示 0.41 m。 In landscape orientation, MF shows 0.41 m.

![Z 7II 横拍时显示 0.41 m 的对焦距离 / Z 7II focus distance of 0.41 m in landscape orientation](images/z7ii-focus-distance-landscape.png)

竖拍时，距离条和 0.19 m 读数随界面转正。 In portrait orientation, the scale and 0.19 m readout rotate with the display.

![Z 7II 竖拍时显示 0.19 m 的对焦距离 / Z 7II focus distance of 0.19 m in portrait orientation](images/z7ii-focus-distance-portrait.png)

## 版本更新 / Version history

### v0.39.0

- 首次加入手动对焦距离读数。转动兼容镜头的对焦环时，原厂距离条上方显示米数或 `∞`。启用「自动旋转信息显示」后，后屏竖拍时读数随距离条一起转正。
- Added a manual focus distance readout in meters or `∞` above the stock scale when turning the focus ring on a compatible lens. With **Auto rotate info display** enabled, the readout rotates with the scale in portrait orientation on the rear monitor.
