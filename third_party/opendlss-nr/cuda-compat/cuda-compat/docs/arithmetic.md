# SM30 arithmetic: the exactness contract as implemented

This document states what the SM30 backend computes, where every rounding
sits, and how each claim is pinned. The canonical spec is upstream
`docs/numerics.md`; this file records the port's implementation of it plus the
separately-labeled browser-compat-v1 mode. Every claim below is enforced by a
test that runs without a GPU.

## The two grids and the two contracts

**E4M3FN** (4-bit exponent, 3-bit mantissa, max 448, no infinities) carries
every activation that crosses a kernel boundary and every GEMM operand.
**IEEE binary16** carries the raw GEMM accumulators, the QKV output, the
residual/skip tensors of the 32-channel blocks, and everything inside a
kernel that the contract publishes as half.

* **Canonical (primary, default)** — the upstream contract:
  * a value is rounded to half first, then to E4M3 from the half, never f32
    straight to E4M3; RNE at both steps; saturation at ±448 (code 0x7e);
  * NaN publishes as +0; the sign of a zero survives (−0 is code 0x80);
  * each F13 group's result is published through `roundF16`; partition
    partial sums fold with `roundF16`; the residual seed is rounded once.
* **browser-compat-v1 (secondary, opt-in per op)** — the observed pinned
  browser behaviour, pinned bit-for-bit by the vendored fixtures:
  * F13 groups accumulate in plain FP32 between rounds (no half publication
    between groups); partition partials fold in FP32; the seed is used raw;
  * GEMM outputs publish through **saturating RTZ** into half and quantize to
    E4 directly from the FP32 value with **even-code midpoint ties**, the sign
    surviving a zero result (`e4m3CodeNearestBrowser`);
  * SiLU outputs publish through the same saturating RTZ half and then encode
    with **ties away from zero**, an input half of −0 publishing as +0
    (`e4m3CodeSiluBrowser`) — this exact two-step spelling is pinned by all
    65,536 finite entries of the observed browser table;
  * the window-attention arithmetic of this port stays canonical in both
    modes: no checked-in fixture pins the browser's window RTZ nuances, so no
    browser-window claim is made (the device block-0 op rejects browser mode
    rather than imply one).

The two contracts are deliberately distinguishable: the test suite asserts
witness elements where canonical and browser results differ
(`tests/test_f13_host.cpp`, per fixture file).

## Decode rules (three distinct ones, all pinned)

| rule | where | definition |
| --- | --- | --- |
| raw decode | conversions | NaN code → NaN (`e4m3ToF32`) |
| published decode | observed E4DE table | NaN code → **signed** zero (sign survives) (`e4m3ToF32Published`) |
| GEMM operand decode | model load / kernels | NaN code → +0, exactly like upstream `Model::fp8MatrixBytes` (`decodeE4Gemm`) |

The shipped model contains no NaN weight codes (upstream `numerics.md`, "NaN
weight codes replaced: 0"), so the substitution guards a case that never
occurs; it is implemented anyway and pinned anyway.

## The F13 chain on FP32 hardware

Every FP8 GEMM output element is a chain of 16-product groups over K in
natural order, each group computed with a shared exponent E and 13 fractional
bits:

```
E     = max(f16Exponent(acc), max over the 16 pairs of e4m3Exponent(a)+e4m3Exponent(b))
units = trunc(acc · 2^(13−E)) + Σ_i trunc(a_i b_i · 2^(13−E))
group = units · 2^(E−13)          (published per contract)
```

Because E4M3 significands have ≤ 4 bits and products have ≤ 8, every scaled
product is an exact dyadic rational and `units` is an exact integer bounded
by the f16 publication range (≤ 477,184 units — asserted by the fixture
generator). The port therefore evaluates the sum in **int64** (`f13GroupRaw`),
which is exactly the reference's double-accumulator arithmetic
(`adaFp8Fdpa16Ref`, vendored verbatim) with no dependence on FP64 throughput —
consumer Kepler runs FP64 at 1/24 rate — and no double-rounding question
between host and device. Bit-equality of the two cores is proven over the
4096-case group fixture, the six GEMM fixtures, and 4,096 randomized triples.

* **K order is part of the result** at group granularity; within a group the
  integer sum is exact, so reordering inside the group is neutral — which is
  precisely why the host may pre-swizzle the weight K rows by the inverse
  chained index while the kernel reads activations in natural order
  (`model_layout.h`; permutation invertibility is tested over a 4096-wide
  sweep, and the swizzled plain matrix is proven equal to the packed oracle
  element-by-element).
* **Split-K partitions** reset the accumulator and fold partials in partition
  order — with `roundF16` per fold in canonical mode, plain FP32 in browser
  mode. The network's native partition structure (FFN contract 4096/1024,
  qkv 1024/512, projection 1024/256) is expressible through the ABI's
  `partition` parameter and is oracle-checked.
* The final 32-chunk may be a single 16-group when K % 32 == 16 (the network
  never produces this; the fixture corpus exercises it — the vendored
  upstream oracle reads out of bounds there, so that fixture is checked
  against the port and the test-local double twin only).
* NaN operands are outside the network's domain; when a test injects them,
  the int64 core falls back to the reference's double path so the degenerate
  case stays bit-faithful.

## The F24 chain (f16 GEMMs)

The 16→32 input adapter and the 32→4 head accumulate in 8-product groups with
24 fractional bits and exact integer accumulation, published through an
exact integer→half conversion (`adaF16Fdpa8` / `fixedToF16`, verbatim ports).
A-operand values are rounded to half on consumption, exactly like the
reference.

## Publications in the block-0 pipeline

Each stage names its rounding (canonical mode; `block0.cuh`):

| stage | arithmetic |
| --- | --- |
| input adapter | F24 f16 GEMM; f16 RNE publication; E4 via half |
| FFN expand | F13 GEMM; cubic SiLU (five half publications, explicit `fmaf`); E4 via half |
| FFN contract | F13 GEMM seeded with the scaled skip (exact f32 product of two halves, rounded once); dual f16+E4 publication |
| fused Q\|K\|V | F13 GEMM from the E4-published residual; f16 RNE publication |
| window normalize | per-half-pair squares (low square in f64, high rounded first), stride 8/4/2/1 tree of `addF16`, `1/sqrt` in f32 then to half; E4 via half |
| window attention | scores: F13 seeded with the physical-order prior, `expWeight` bit trick (no max subtraction); softmax tree in physical key order with `addF16` at every level; weights published on the E4 grid; value chain: four F13 groups in group order |
| projection | F13 GEMM seeded with the attention skip; E4 via half |

The two approximations upstream matches by outcome rather than instruction
(`inversesqrt`/`rsqrt.approx` and the reciprocal spellings) are absorbed by
the E4 grid exactly as upstream documents; this port spells both as correctly
rounded f32 `1/sqrt` and `1/x`, which the oracle comparisons confirm.

## What is pinned by what

| oracle | pins |
| --- | --- |
| `numerics.bin` (vendored, hash-locked) | E4 encode over all 65,536 half patterns; published decode over all 256 codes; canonical SiLU and window exp over all finite halves; 32,768 f32→f16 RNE cases |
| `browser-silu-observed.bin` (vendored, hash-locked) | browser-compat-v1 SiLU half + E4 over all finite halves |
| `f13/*.bin` (regenerable, `tools/generate_sm30_fixtures.py`) | F13 raw group sums; multi-group chains with partitions and scaled seeds; RTZ and direct-E4 browser publications |
| vendored `upstream_oracle.cpp` (MIT, verbatim arithmetic) | FP8/f16 GEMM elements (packed path vs plain path), window normalize, whole-window attention |
| static audit (`scripts/audit_sm30.py`) | no tensor cores / cooperative groups / unmasked shuffles / fast-math intrinsics or flags; sm_30-only arch flags |

Signed-zero publication is pinned by the E4EN table; the upstream oracle's
value-domain helpers canonicalize −0 to +0 (upstream `verify` compares values,
`parity` compares bits), so oracle comparisons treat the two zero codes as
equal and the bit-level zero claim rests on the E4EN table.
