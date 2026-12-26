"""Full-frame stride-eight proposals and stride-four local bird heads."""
import torch
from torch import nn
from torch.nn import functional as F


def rounded(value, scale, round_fn, low, high):
    fixed = round_fn(value * scale).clamp(low, high) / scale
    return value + (fixed - value).detach()


def quantized_conv(x, layer, bn=None):
    weight = layer.weight
    bias = layer.bias if layer.bias is not None else torch.zeros_like(bn.running_mean)
    if bn is not None:
        scale = bn.weight * torch.rsqrt(bn.running_var + bn.eps)
        weight = weight * scale[:, None, None, None]
        bias = (bias - bn.running_mean) * scale + bn.bias
    with torch.no_grad():
        bound = (weight.abs().flatten(1).sum(1)*8192 + bias.abs()*512).max().clamp_min(1e-9)
        limit = torch.minimum(32766 / weight.abs().max().clamp_min(1e-9), (2**31 - 2**20) / bound)
        scale = 2. ** limit.log2().floor().clamp(4, 12)
    weight = rounded(weight, scale, torch.round, -32767, 32767)
    bias = rounded(bias, scale*512, torch.round, -2**31, 2**31-1)
    low = 0 if bn is not None else -8192
    result = F.conv2d(x, weight, bias, layer.stride, layer.padding, groups=layer.groups)
    result = result.clamp(low/512, 8191/512)
    return rounded(result + .5/512, 512, torch.floor, low, 8191)


class ConvNorm(nn.Sequential):
    qat = False

    def forward(self, x):
        if self.qat:
            return quantized_conv(x, self[0], self[1])
        return super().forward(x)


def conv(cin, cout, kernel=1, stride=1, groups=1):
    return ConvNorm(nn.Conv2d(cin, cout, kernel, stride, kernel // 2, groups=groups, bias=False),
                    nn.BatchNorm2d(cout), nn.ReLU())


def block(cin, cout, stride=1):
    return nn.Sequential(conv(cin, cin, 3, stride, cin), conv(cin, cout))


def up(x):
    return nn.functional.interpolate(x, scale_factor=2, mode='nearest')


class Detector(nn.Module):
    def __init__(self, head, *, joint=False):
        super().__init__()
        fine, mid, context, out = (12, 16, 32, 5) if head else (8, 16, 44, 12 if joint else 8)
        self.qat = False
        self.stem = conv(5, 8)
        self.fine = block(8, fine)
        self.mid = block(fine, mid, 2)
        self.deep = block(mid, 24, 2)
        self.context = nn.Sequential(block(24, 48), block(48, context), block(context, 24 if head else 32))
        self.project_mid = conv(24 if head else 32, mid)
        self.project_fine = conv(mid, fine)
        self.points = nn.Conv2d(fine, out, 1)
        nn.init.constant_(self.points.bias[0], -4.6)
        nn.init.constant_(self.points.bias[4 if head else 5], -4.6)
        if joint:
            nn.init.constant_(self.points.bias[9], -4.6)

    def forward(self, image):
        fine = self.fine(self.stem(image))
        mid = self.mid(fine)
        deep = self.context(self.deep(mid))
        fused = mid + up(self.project_mid(deep))
        if self.qat:
            fused = fused.clamp_max(8191/512)
        output = fine + up(self.project_fine(fused))
        if self.qat:
            return quantized_conv(output.clamp_max(8191/512), self.points)
        return self.points(output)


def enable_qat(model):
    model.qat = True
    for layer in model.modules():
        if isinstance(layer, ConvNorm):
            layer.qat = True
