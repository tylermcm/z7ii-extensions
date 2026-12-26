# Z72 汽车检测模型

模型使用鸟类 AF 实验版的全画面检测结构和定点卷积内核。输入为 `384×256` 灰度帧，每个 `8×8` 单元提取四个象限均值和亮度范围。网络输出 `48×32` 个候选位置，每个位置包含 8 个 Q9 值，依次为汽车分数、横纵中心偏移、宽高和 3 个保留通道。中心偏移是单元内的 `sigmoid` 值，宽高为 `8 × exp(输出)` 像素。`replay.c` 提取最高分的位置供离线验收。

## 复现训练和验收

在仓库根目录用 Python 3.12 运行。预处理需要 NumPy、OpenCV 和 SciPy，训练需要 PyTorch，定点验收需要 LLVM 和 Unicorn。准备阶段会在 `cache` 下写入约 5 GiB 中间数据。验收完成后可以删除该目录。

```powershell
$python = 'python'
$run = 'artifacts/validation/vehicle-af-v1'
& $python tools/vehicle_detector/prepare.py 'path/to/datasets' "$run/cache" --compcars-train 70000
& $python tools/vehicle_detector/train.py "$run/cache" $run --epochs 16 --batch 128
& $python tools/vehicle_detector/train.py "$run/cache" "$run/refine" --epochs 4 --batch 128 --refine-from "$run/vehicle.pt"
$base = Get-Content "$run/selected-epoch.json" -Raw | ConvertFrom-Json
$refined = Get-Content "$run/refine/selected-epoch.json" -Raw | ConvertFrom-Json
$selected = $run
if ($refined.iou50 -gt $base.iou50 -or ($refined.iou50 -eq $base.iou50 -and $refined.center_hit -gt $base.center_hit)) {
    $selected = "$run/refine"
}
& $python tools/vehicle_detector/verify.py "$run/cache" $selected
```

训练使用 CompCars 的整车框、Stanford Cars 的训练框和本地 MBAOD 的飞行物画面。训练时随机裁切、翻转和改变亮度，并将部分样本拼接以增加较小目标和多目标画面。CompCars 官方分类测试图像及 Stanford Cars 官方测试图像仅用于最终评估。两套汽车训练数据各自划出校准子集。MBAOD 的 Train V1、Valid 和 Test Clean 分别用于训练、校准和最终评估。每张人工标注的汽车图片监督一个主车框。 [CompCars 数据集](https://mmlab.ie.cuhk.edu.hk/datasets/comp_cars/)

`vehicle.pt` 保存校准表现最好的浮点权重。微调阶段增加逐帧峰值损失，用来拉开汽车标注中心的分数和背景画面的最高分。`vehicle_weights.h` 含 C 层描述及 Q9 分数门槛，`weights-q16.bin` 含小端 int16 卷积权重和 int32 偏置，按层交替存放。`network.json` 记录权重大小和 SHA-256，`metrics.json` 记录浮点和定点结果。默认门槛把 MBAOD 校准集每帧最高分的误报率限制在 1% 以内，另报告 5% 校准门槛下的结果。测试指标以每张图的最高分候选为准，中心命中要求通过门槛且中心落进标注框，IoU≥0.50 命中要求通过门槛且预测框和标注框的交并比达到 0.50。报告另按标注框长边统计定点测试结果。

定点验收在主机上回放完整留出集，并在 Cortex-A7 仿真中比较抽样帧的候选位置和原始定点输出。实机取景、对焦耗时和道路视频表现需要实机数据验证。
