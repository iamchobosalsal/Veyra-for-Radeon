# Radeon 1.0.1 validation record

Date: 2026-11-29. Windows x64, AMD Radeon RX 9070 XT, driver 32.0.32029.2010. The installed AMD driver supplied HIP; the runtime reported `gfx1201`, passed its device self-test, and executed all 80 required modules without fallback.

## Changes verified

The two-layer SDR NR path now preserves the second model's reconstruction and stabilizes its combined correction against the first layer's original input. The selected response is 80 ms. Individual history samples are checked against source motion and change; reset and newly revealed content use the current result. First-layer inference, model settings, source resolution and disabled color controls are unchanged.

This path requires exactly two adjacent AMD NR layers with matching processing dimensions and no per-layer temporal or protection processing. Other layouts retain their existing behavior. SDR NR followed by Video HDR is eligible; native HDR NR input was not qualified by this comparison.

Video HDR now expands luminance rather than the largest color channel, maintains black/gray/white anchors across contrast settings, and preserves luminance during saturation and gamut handling. The gray anchor uses encoded sRGB 50%. The old implementation could over-amplify saturated colors and lower white output when contrast changed.

The portable package also replaces a Windows 8.1 `D3Dcompiler_47.dll` that rejected the NR codec's `cs_5_1` target. An existing compiled cache had concealed this first-run failure. The replacement is the Microsoft-signed Windows SDK x64 redistributable, version 10.0.26100.9457. Packaging now compiles a small `cs_5_1` shader before accepting that dependency.

## Identical-input actual NR comparison

Both old and new implementations processed the same 64-frame outdoor sequence and the same 64-frame indoor sequence: 3840×2160 source, two Small NR layers at 1920×1080, style 0, strength 1, explicit layer temporal processing off, and full-resolution FidelityFX optical flow. HDR, frame generation, output hold and color grading were disabled for this isolated NR comparison. They were checked separately below.

Each of the four runs performed 128 actual model evaluations and produced 512 finite stage readbacks. The fresh outdoor baseline matched all 512 historical reference outputs exactly. In both scenes, the old/new source, first-layer input/output, raw outputs of both models and motion were bit-identical across all 64 frames. This isolates the intended second-layer refinement change.

The following metric measures source-motion-aligned temporal residual RMS within stable, comparable regions. It is not a percentage of all visible flicker removed.

| Region | Change from previous Radeon version | Stable pixel pairs |
|---|---:|---:|
| Outdoor face | −29.1% | 693,589 |
| Outdoor arm | −26.2% | 628,744 |
| Outdoor bright regions | −30.5% | 5,334,958 |
| Indoor frontal face | −16.8% | approximately 2.74 million |
| Indoor profile face | −22.1% | approximately 4.43 million |
| Indoor bright regions | −36.6% | approximately 2.12 million |

Fixed-display comparisons retained facial, hair and clothing detail without an obvious new doubled edge in the inspected frames. A subsequent live-use check also reported that flicker was nearly absent in the tested scene. Indoor facial grain remains coarser than the NVIDIA reference; this release does not claim NVIDIA-equivalent character rendering.

The indoor recording's earlier processing history is unknown. It is repeatable identical input, not certified unprocessed capture or ground truth. A very small indoor highlight selection had only 11 comparable pixel pairs and was excluded from improvement claims. Disocclusions are excluded from the stable-region metric, so that metric alone is not a proof against all ghosting.

## Saved settings and HDR integration

The saved two-layer profile was replayed separately on both implementations and both scenes using the live capture color contract: NV12, limited BT.709 matrix, preserved sRGB SDR codes, 1080p optical flow, output hold strength 0.8 and RIFE 2×. Native 4K bypassed super-resolution; color grading and HDR remained off, matching that profile.

Each of these four runs completed **64 real frames, 63 generated frames and 128 NR evaluations**. Eight real and seven generated readbacks per scene were inspected for dimensions, opacity, black output and obvious new edge/shape corruption. They passed. These sparse samples establish compatibility and permit still inspection; they are not used as a flicker score.

Actual RX 9070 XT GPU tests passed HDR curve anchors, finite gamut, monotonicity over 81 control combinations, saturation behavior, static repeatability, highlight-guide continuity and invalid-input containment. A separate packaged test with an initially empty shader cache ran two NR layers, RIFE 2× and 4K HDR10 together: six real frames, four generated frames and 12 NR evaluations, including history resets. This smoke test used 600-nit HDR settings and is distinct from the saved SDR profile.

The package's original model/flag contents and eight local verification profile files were hash-checked after testing. Public downloads include Small/Original models and shared assets, but exclude personal profiles, device selections, recordings, logs, local model references and generated caches. Original model provenance remains in [NR_BUNDLE_PROVENANCE.md](NR_BUNDLE_PROVENANCE.md).

## Timing and limits

After excluding the first eight frames, diagnostic NR-layer-2 GPU queue timing had a median around 6.2 ms for the candidate versus 7.3 ms for the prior version. These tests include diagnostic synchronization, and intermittent timing spikes remained. This is not a capture-to-display latency measurement or a sustainable-FPS benchmark.

NR stability improvement is supported for the tested two-layer paths. Three or more layers, arbitrary protection/temporal configurations, native HDR NR input, every GPU/driver combination and long-session behavior were not established by these tests. Earlier FSR coverage remains historical coverage rather than a newly repeated 1.0.1 benchmark.

## Reproduction sources

The source includes `tests/radeon/NrStackQualityProbe.cpp`, `NrMatchedProbe.h`, `NrRecordedReplay.cpp`, `HdrMatchedProbe.cpp`, `VideoHdrCurveGpuTests.cpp`, and `tests/integration/NrTemporalGpuTests.cpp`. Inputs, model folders and output directories are supplied at runtime; private video fixtures and personal paths are not embedded in these diagnostics. `scripts/radeon/shader_compiler_check.py` reproduces the cold compiler capability check.
