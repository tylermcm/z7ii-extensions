use std::array::from_fn;

type Color = [f64; 3];
// Z 7II C 1.70, sRGB. Map the 24 gray patches in DSC_6220–6224
// through the L-slot Q12 gains. Endpoints anchor black and white.
const STAGE: [[f64; 26]; 3] = [
    [
        0.239843,
        0.26240714489411765,
        0.2636781622745098,
        0.26739725094117645,
        0.2721219639686274,
        0.2778601914196078,
        0.2833330258509804,
        0.28686060117647055,
        0.2984188258196078,
        0.31260085496470585,
        0.33640858258823525,
        0.3501079309960784,
        0.37277371380392155,
        0.38966572981960784,
        0.4110125946666667,
        0.43278075466666666,
        0.45309261599999995,
        0.4697789946666666,
        0.4870674643058823,
        0.4999475262588235,
        0.5125433600235294,
        0.5220770239294117,
        0.5278945103294118,
        0.5336313947058824,
        0.5383770156,
        0.562284,
    ],
    [
        0.118729,
        0.14236691129411766,
        0.14369841294117647,
        0.14759448294117647,
        0.1525440322352941,
        0.15855532635294117,
        0.16428859811764707,
        0.1679840411764706,
        0.1800922903529412,
        0.19494920376470587,
        0.22142421270588236,
        0.23988678476862746,
        0.27043339443137254,
        0.29319871535686276,
        0.32198697311372554,
        0.35136190911372556,
        0.3787716500705882,
        0.4012890013490196,
        0.42227188569411767,
        0.43762817374117646,
        0.45264558997647064,
        0.46401212607058817,
        0.47094803967058824,
        0.47778785529411766,
        0.4834458344,
        0.511949,
    ],
    [
        0.150815,
        0.1628487336,
        0.16352658266666667,
        0.165510018,
        0.16802976506666667,
        0.17109003173333334,
        0.17400876106666666,
        0.17589006,
        0.18205420213333334,
        0.1896176512,
        0.20224886870588235,
        0.2093787618352941,
        0.22117527976470588,
        0.2299668124235294,
        0.24159573499607845,
        0.25395599099607846,
        0.26548934089411763,
        0.27496409264313726,
        0.28745128538823533,
        0.29706857548235294,
        0.3064736379529412,
        0.3135922381411764,
        0.3179360413411765,
        0.32221966058823526,
        0.32576312279999997,
        0.343614,
    ],
];
const JPEG: [f64; 26] = [
    0.0,
    0.12769659175956963,
    0.13340947952971813,
    0.14530482381782248,
    0.16139180393959052,
    0.17919645103746154,
    0.1968204043366734,
    0.20567511038765135,
    0.23429947412407484,
    0.26688507515667054,
    0.31387860466452205,
    0.34418050685121104,
    0.39106379061094293,
    0.42486980719074396,
    0.4699662106055363,
    0.5169219425702856,
    0.5715141872733144,
    0.6195074866788014,
    0.6697275583616578,
    0.7124208278598076,
    0.7563573607111448,
    0.7915726331095913,
    0.8182000526400304,
    0.8454561308019302,
    0.8753918552210689,
    1.0,
];
const SLOTS: [usize; 32] = [
    24, 25, 26, 27, 28, 29, 30, 31, 23, 22, 21, 20, 19, 18, 17, 16, 0, 1, 2, 3, 4, 5, 6, 7, 15, 14,
    13, 12, 11, 10, 9, 8,
];

struct Cube {
    size: usize,
    low: Color,
    high: Color,
    nodes: Vec<Color>,
}

fn number(word: &str) -> Result<f64, String> {
    word.parse::<f64>()
        .ok()
        .filter(|v| v.is_finite())
        .ok_or_else(|| format!("无效数值 {word}"))
}

impl Cube {
    fn parse(text: &str) -> Result<Self, String> {
        let mut size = 0usize;
        let mut low = [0.; 3];
        let mut high = [1.; 3];
        let mut nodes = Vec::new();
        for (line_no, line) in text.trim_start_matches('\u{feff}').lines().enumerate() {
            let mut words = line.split('#').next().unwrap().split_whitespace();
            let Some(tag) = words.next() else { continue };
            if tag == "TITLE" && nodes.is_empty() {
                continue;
            }
            if tag.starts_with("LUT_1D") {
                return Err("仅支持独立 3D LUT".into());
            }
            match (tag, words.next(), words.next(), words.next(), words.next()) {
                ("LUT_3D_SIZE", Some(n), None, None, None) if size == 0 => {
                    size = n.parse().unwrap_or(0);
                    if !(2..=65).contains(&size) {
                        return Err("3D LUT 边长应在 2 到 65 之间".into());
                    }
                }
                ("LUT_3D_INPUT_RANGE", Some(a), Some(b), None, None) if nodes.is_empty() => {
                    low = [number(a)?; 3];
                    high = [number(b)?; 3];
                }
                ("DOMAIN_MIN" | "DOMAIN_MAX", Some(a), Some(b), Some(c), None)
                    if nodes.is_empty() =>
                {
                    let values = [number(a)?, number(b)?, number(c)?];
                    if tag == "DOMAIN_MIN" {
                        low = values
                    } else {
                        high = values
                    }
                }
                (a, Some(b), Some(c), None, None) if nodes.len() < size.pow(3) => {
                    nodes.push([number(a)?, number(b)?, number(c)?])
                }
                _ => return Err(format!("第 {} 行格式错误或数据过多", line_no + 1)),
            }
        }
        if size == 0 || nodes.len() != size.pow(3) {
            return Err(format!("3D LUT 数据不完整，已读 {} 个节点", nodes.len()));
        }
        for i in 0..3 {
            if low[i] >= high[i] || !(high[i] - low[i]).is_finite() {
                return Err("输入范围必须递增".into());
            }
        }
        Ok(Self {
            size,
            low,
            high,
            nodes,
        })
    }

    fn sample(&self, rgb: Color) -> Color {
        let n = self.size;
        let pos: Color = from_fn(|i| {
            ((rgb[i] - self.low[i]) / (self.high[i] - self.low[i])).clamp(0., 1.) * (n - 1) as f64
        });
        let [r, g, b] = pos.map(|x| (x as usize).min(n - 2));
        let start = r + n * (g + n * b);
        let weights = |x: f64, i: usize| [1. - (x - i as f64), x - i as f64];
        let mut out = [0.; 3];
        for (z, wz) in weights(pos[2], b).into_iter().enumerate() {
            for (y, wy) in weights(pos[1], g).into_iter().enumerate() {
                for (x, wx) in weights(pos[0], r).into_iter().enumerate() {
                    let node = self.nodes[start + x + n * (y + n * z)];
                    for i in 0..3 {
                        out[i] += node[i] * (wx * wy * wz);
                    }
                }
            }
        }
        out.map(|value| value.clamp(0., 1.))
    }
}

fn interp(x: f64, src: &[f64], dst: &[f64]) -> f64 {
    let hi = src.partition_point(|v| *v < x);
    if hi == 0 {
        return dst[0];
    }
    let lo = hi - 1;
    if hi == src.len() {
        return dst[lo];
    }
    if x == src[hi] {
        return dst[hi];
    }
    dst[lo] + (dst[hi] - dst[lo]) / (src[hi] - src[lo]) * (x - src[lo])
}

fn ycc([r, g, b]: Color) -> Color {
    [
        0.299 * r + 0.587 * g + 0.114 * b,
        -0.168736 * r - 0.331264 * g + 0.5 * b,
        0.5 * r - 0.418688 * g - 0.081312 * b,
    ]
}

// Only two adjacent sectors contribute for each chroma component.
fn features([_, cb, cr]: Color) -> [(usize, f64); 4] {
    let hue = (cr.atan2(cb) * (32. / std::f64::consts::TAU)).rem_euclid(32.);
    let a = hue as usize % 32;
    let b = (a + 1) % 32;
    let f = hue.fract();
    [
        (a, cb * (1. - f)),
        (b, cb * f),
        (32 + a, cr * (1. - f)),
        (32 + b, cr * f),
    ]
}

type Matrix = [[f64; 64]; 64];
type Coefficients = [Color; 64];
fn solve(mut matrix: Matrix, mut rhs: Coefficients) -> Coefficients {
    // Cyclic first-difference penalty plus ridge makes the system positive definite.
    for i in 0..64 {
        matrix[i][i] += 0.57;
        for offset in [1, 31] {
            matrix[i][i / 32 * 32 + (i + offset) % 32] -= 0.25;
        }
    }
    for k in 0..64 {
        for i in k + 1..64 {
            let factor = matrix[i][k] / matrix[k][k];
            for j in k + 1..64 {
                matrix[i][j] -= factor * matrix[k][j];
            }
            for c in 0..3 {
                rhs[i][c] -= factor * rhs[k][c];
            }
        }
    }
    for i in (0..64).rev() {
        for c in 0..3 {
            for j in i + 1..64 {
                rhs[i][c] -= matrix[i][j] * rhs[j][c];
            }
            rhs[i][c] /= matrix[i][i];
        }
    }
    rhs.map(|row| row.map(|v| (v * 256.).round_ties_even().clamp(-128., 128.)))
}

fn grid(steps: usize, offset: f64) -> impl Iterator<Item = Color> {
    (0..steps.pow(3)).map(move |i| {
        [i / steps / steps, i / steps % steps, i % steps].map(|v| (v as f64 + offset) / 16.)
    })
}

// Pool adjacent decreasing samples before projecting a reversing gray ramp
// onto the monotone ISP curves. This never changes the JPEG lookup.
fn monotone(values: &mut [Color]) {
    for c in 0..3 {
        let mut runs: Vec<(f64, usize)> = Vec::new();
        for v in values.iter() {
            runs.push((v[c], 1));
            while runs.len() > 1 {
                let n = runs.len();
                let (x, a) = runs[n - 2];
                let (y, b) = runs[n - 1];
                if x / a as f64 <= y / b as f64 {
                    break;
                }
                runs.truncate(n - 2);
                runs.push((x + y, a + b));
            }
        }
        let mut i = 0;
        for (sum, count) in runs {
            for v in &mut values[i..i + count] {
                v[c] = sum / count as f64;
            }
            i += count;
        }
    }
}

pub fn convert(text: &str) -> Result<(Vec<u8>, Vec<u8>), String> {
    let cube = Cube::parse(text)?;
    let knots: [f64; 129] = from_fn(|i| (32 * i).min(4095) as f64 / 4095.);
    let neutral = knots.map(|v| cube.sample([v; 3]));
    let mut payload = Vec::new();
    let mut curves = [[0.; 129]; 3];
    let mut pooled = neutral;
    monotone(&mut pooled);
    let reversing = neutral
        .iter()
        .flatten()
        .zip(pooled.iter().flatten())
        .any(|(a, b)| (a - b).abs() > 1. / 255.);
    for c in 0..3 {
        let stage = knots.map(|x| interp(x, &JPEG, &STAGE[c]));
        let project = |ramp: &[Color; 129]| {
            let delta: [f64; 129] = from_fn(|i| interp(ramp[i][c], &JPEG, &STAGE[c]) - stage[i]);
            let mut last = 0.0_f64;
            knots.map(|x| {
                let value = (x + interp(x, &stage, &delta)).clamp(0., 1.);
                last = last.max((value * 4095.).round_ties_even());
                last
            })
        };
        let original = project(&neutral);
        let smooth = project(&pooled);
        for i in 0..129 {
            // Blend the two monotone fits used in the on-camera chart trial.
            let value = if reversing {
                (0.75 * smooth[i] + 0.25 * original[i]).round_ties_even()
            } else {
                original[i]
            };
            payload.extend((value as u16).to_le_bytes());
            curves[c][i] = value / 4095.;
        }
        if reversing {
            // Live view samples every other node of the 129-entry file.
            for i in (1..128).step_by(2) {
                curves[c][i] = (curves[c][i - 1] + curves[c][i + 1]) * 0.5;
            }
        }
    }
    let base = |rgb: Color| -> Color {
        from_fn(|c| {
            let x = interp(rgb[c], &JPEG, &STAGE[c]);
            interp(interp(x, &knots, &curves[c]), &STAGE[c], &JPEG)
        })
    };
    let mut matrix = [[0.; 64]; 64];
    let mut rhs = [[0.; 3]; 64];
    for rgb in grid(17, 0.) {
        let source = ycc(base(rgb));
        let target = ycc(cube.sample(rgb));
        let weights = features(source);
        for (i, w) in weights {
            for (j, v) in weights {
                matrix[i][j] += w * v;
            }
            for c in 0..3 {
                rhs[i][c] += w * (target[c] - source[c]);
            }
        }
    }
    let mut coeff = solve(matrix, rhs);
    // Keep chroma correction only if it improves the interleaved validation grid.
    let mut improvement = 0.;
    for rgb in grid(16, 0.5) {
        let original = base(rgb);
        let target = cube.sample(rgb);
        let mut corrected = ycc(original);
        for (i, w) in features(corrected) {
            for c in 0..3 {
                corrected[c] += w * coeff[i][c] / 256.;
            }
        }
        let [y, cb, cr] = corrected;
        let fitted = [
            y - 0.000001218894 * cb + 1.401999589 * cr,
            y - 0.344135678 * cb - 0.714136156 * cr,
            y + 1.772000066 * cb + 0.000000406 * cr,
        ];
        for c in 0..3 {
            improvement +=
                (original[c] - target[c]).powi(2) - (fitted[c].clamp(0., 1.) - target[c]).powi(2);
        }
    }
    if improvement <= 0. {
        coeff.fill([0.; 3]);
    }
    for c in [1, 2, 0] {
        for bank in coeff.chunks_exact(32) {
            let mut row = [0i16; 32];
            for (i, &slot) in SLOTS.iter().enumerate() {
                row[slot] = bank[i][c] as i16;
            }
            for value in row {
                payload.extend(value.to_le_bytes());
            }
        }
    }
    let hash = payload.iter().fold(2166136261u32, |hash, &byte| {
        (hash ^ byte as u32).wrapping_mul(16777619)
    });
    let mut output = b"ISP1".to_vec();
    output.extend(hash.to_le_bytes());
    output.resize(16, 0);
    output.extend(payload);
    let table = jpeg_table(&cube, &output)?;
    Ok((output, table))
}

// The JPEG table addresses every 8-bit (Cr, Cb, Y) triplet. Keep the original
// codes as the baseline so identity also preserves out-of-gamut input.
fn jpeg_table(cube: &Cube, preview: &[u8]) -> Result<Vec<u8>, String> {
    let mut blocks = Vec::with_capacity(256 * 256 * 8);
    for cr in -128..128 {
        for cb in -128..128 {
            let (u, v) = (cb as f64, cr as f64);
            let offsets = [
                -0.0000012188941886790896 * u + 1.4019995886573404 * v,
                -0.34413567816533663 * u - 0.7141361555818124 * v,
                1.7720000660738162 * u + 0.00000040629806304661396 * v,
            ];
            for block in 0..8 {
                let mut base = [0u8; 3];
                let mut delta = [[0u8; 32]; 3];
                for i in 0..32 {
                    let y = (block * 32 + i) as f64;
                    let rgb = offsets.map(|x| ((y + x) / 255.).clamp(0., 1.));
                    let mapped = cube.sample(rgb);
                    let change = ycc(from_fn(|c| mapped[c] - rgb[c]));
                    for c in 0..3 {
                        let code = ([y, u, v][c] + 255. * change[c] + [0., 128., 128.][c])
                            .clamp(0., 255.)
                            .round_ties_even() as u8;
                        if i == 0 {
                            base[c] = code;
                        }
                        delta[c][i] = code.wrapping_sub(base[c]);
                    }
                }
                blocks.push(Block { base, delta });
            }
        }
    }
    let mut output = match compact(&blocks) {
        Some(data) => data,
        None => extended(&blocks).unwrap_or_else(|| uncompressed(&blocks)),
    };
    let hash = preview
        .iter()
        .chain(&output[16..])
        .fold(2166136261u32, |h, &b| (h ^ b as u32).wrapping_mul(16777619));
    let len = (output.len() - 16) as u32;
    output[4..8].copy_from_slice(&hash.to_le_bytes());
    output[8..12].copy_from_slice(&256u32.to_le_bytes());
    output[12..16].copy_from_slice(&len.to_le_bytes());
    Ok(output)
}

struct Block {
    base: [u8; 3],
    delta: [[u8; 32]; 3],
}

fn compact(input: &[Block]) -> Option<Vec<u8>> {
    use std::collections::BTreeMap;
    const LIMITS: [usize; 3] = [4096, 16384, 16384];
    let mut dictionaries: [BTreeMap<[u8; 32], usize>; 3] = from_fn(|_| BTreeMap::new());
    let mut blocks = Vec::with_capacity(input.len());
    for &Block { base, delta } in input {
        let mut word = u32::from_le_bytes([base[0], base[1], base[2], 0]) as u64;
        for c in 0..3 {
            let dict = &mut dictionaries[c];
            let next = dict.len();
            let index = *dict.entry(delta[c]).or_insert(next);
            if index >= LIMITS[c] {
                return None;
            }
            word |= (index as u64) << [24, 36, 50][c];
        }
        blocks.push(word);
    }
    // Canonical pattern order matches the R16 reference encoder.
    let mut remap: [Vec<u64>; 3] = from_fn(|c| vec![0; dictionaries[c].len()]);
    let mut output = vec![0; 16 + blocks.len() * 8];
    for (c, dict) in dictionaries.into_iter().enumerate() {
        let end = output.len() + LIMITS[c] * 32;
        for (rank, (pattern, index)) in dict.into_iter().enumerate() {
            remap[c][index] = rank as u64;
            output.extend(pattern);
        }
        output.resize(end, 0);
    }
    for (dst, word) in output[16..].chunks_exact_mut(8).zip(blocks) {
        let mut packed = word & 0xffffff;
        for (c, shift) in [24, 36, 50].into_iter().enumerate() {
            packed |= remap[c][(word >> shift) as usize & (LIMITS[c] - 1)] << shift;
        }
        dst.copy_from_slice(&packed.to_le_bytes());
    }

    output[..4].copy_from_slice(b"Y3D2");
    Some(output)
}

// Y3D3 shares patterns across channels. Each 32-byte pattern references
// four 8-byte sequences. IDs follow first occurrence, independent of map order.
fn extended(blocks: &[Block]) -> Option<Vec<u8>> {
    use std::collections::HashMap;
    const CAPACITY: usize = 8 * 1024 * 1024 + 640 * 1024;
    let mut patterns = HashMap::<[u8; 32], u32>::new();
    let mut parts = HashMap::<[u8; 8], u32>::new();
    let mut refs = Vec::new();
    let mut upper = Vec::new();
    let mut samples = Vec::new();
    let mut out = vec![0; 32 + blocks.len() * 10];
    out[..4].copy_from_slice(b"Y3D3");
    // Assign Y first so its 18-bit IDs occupy the low end of the shared
    // dictionary. Cb and Cr can use the entire 19-bit address space.
    for c in 0..3 {
        for (b, dst) in blocks.iter().zip(out[32..].chunks_exact_mut(10)) {
            let next = patterns.len() as u32;
            let id = *patterns.entry(b.delta[c]).or_insert(next);
            if id >= (1 << [18, 19, 19][c]) {
                return None;
            }
            if id == next {
                let mut high = 0u8;
                for (i, seq) in b.delta[c].chunks_exact(8).enumerate() {
                    let n = parts.len() as u32;
                    let idx = *parts.entry(<[u8; 8]>::try_from(seq).unwrap()).or_insert(n);
                    if idx >= 1 << 18 {
                        return None;
                    }
                    if idx == n {
                        samples.extend_from_slice(seq);
                    }
                    refs.extend((idx as u16).to_le_bytes());
                    high |= ((idx >> 16) as u8) << (2 * i);
                }
                upper.push(high);
                if out_len(blocks.len(), patterns.len(), parts.len()) > CAPACITY {
                    return None;
                }
            }
            dst[c] = b.base[c];
            dst[3] |= ((id >> 16) as u8) << [0, 2, 5][c];
            dst[4 + 2 * c..6 + 2 * c].copy_from_slice(&(id as u16).to_le_bytes());
        }
    }
    out[16..20].copy_from_slice(&(patterns.len() as u32).to_le_bytes());
    out[20..24].copy_from_slice(&(parts.len() as u32).to_le_bytes());
    out.extend(refs);
    out.extend(upper);
    out.extend(samples);
    out.resize(16 + out_len(blocks.len(), patterns.len(), parts.len()), 0);
    Some(out)
}

// Same Cr/Cb/Y traversal as the camera. Store three bytes per entry;
// the two E6s add the alignment byte as each chunk arrives.
fn uncompressed(blocks: &[Block]) -> Vec<u8> {
    let mut out = Vec::with_capacity(16 + blocks.len() * 96);
    out.resize(16, 0);
    out[..4].copy_from_slice(b"Y3D4");
    for block in blocks {
        for i in 0..32 {
            for c in 0..3 {
                out.push(block.base[c].wrapping_add(block.delta[c][i]));
            }
        }
    }
    out
}

fn out_len(blocks: usize, patterns: usize, parts: usize) -> usize {
    // The camera uses the compact payload length to select Y3D2.
    (16 + blocks * 10 + patterns * 9 + parts * 8)
        .next_multiple_of(64)
        .max(5_373_952 + 64)
}
