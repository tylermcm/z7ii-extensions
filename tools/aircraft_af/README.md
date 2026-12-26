# 飞机识别模型

模型用于从尼康 Z 7II 的 384×256 灰度取景帧中选出一架飞机，输出中心、宽、高和置信分数。模型沿用鸟类级联粗检网络的五通道输入、8 像素步长以及 Q9 定点推理。训练使用飞机整机框，取景对焦点取预测框中心。

## 训练与回放

在仓库根目录运行。需要 Python 3.12、PyTorch、NumPy、OpenCV 和 LLVM clang。

```powershell
$python = 'python'
$dataset = 'path/to/datasets'
$run = 'artifacts/aircraft-af-retrain'
& $python -B tools/aircraft_af/aircraft_data.py $dataset "$run/cache"
& $python -B tools/aircraft_af/train.py "$run/cache" "$run/base" --epochs 24
& $python -B tools/aircraft_af/evaluate.py "$run/cache" "$run/base" $dataset
```

FGVC-Aircraft 使用官方训练、验证、测试划分，并裁去图像底部的 20 像素版权条。MBAOD 使用 Clean V1 的原有划分，只有 `airplane` 标注作为正例，其他类别提供干扰样本。KI4Flight 的 flight 1 用于训练，flight 2 的两个视角用于测试，flight 3 与手机组用于验证。训练阶段的权重选择以 FGVC-Aircraft 与 MBAOD 验证图像的平均单候选 AP50 为准。

本次保留首轮第 13 个 epoch 的权重。另以 `--epochs 16 --weights "$run/base/aircraft.pt"` 做过微调，最高平均单候选 AP50 为 47.03%，首轮为 47.22%。

## 输出文件

- `aircraft.pt` 是 `tools/bird_cascade/model.py` 中 `Detector(False)` 的 PyTorch 权重。输出前五个通道依次是飞机分数、中心的横纵偏移、框宽高的对数。分数和中心偏移通道使用 sigmoid，框宽高是 `8 * exp(value)`。
- `aircraft_weights.h` 包含定点权重、每层移位和 `AIRCRAFT_GATE_Q9`。门槛通过验证集校准，在无飞机画误报率不超过 5% 的范围内优化框检测 F1。`aircraft-q16.bin` 是相同的权重与偏置，按网络层顺序存放。`network.json` 记录体积、运算量与校验值。
- `aircraft_replay.dll` 的 `aircraft_replay_frame` 接收一帧连续的 384×256 灰度字节和长度为 5 的 `int32_t` 输出数组。依次返回 Q9 分数、中心横纵坐标、框宽高。置信分数达到 `AIRCRAFT_GATE_Q9` 时接受该候选。
- `metrics.json` 按数据集和尺寸报告离线结果，尺寸取每帧最大飞机框的最长边。框召回统计过门槛且 IoU 达到 0.5 的正例帧，中心命中率统计过门槛且预测点位于标注框内的正例帧。单候选 AP50 每帧最多计一个候选。

交付的权重已进行离线 C 回放。机内运行时间和连续对焦效果需在相机上验证。
