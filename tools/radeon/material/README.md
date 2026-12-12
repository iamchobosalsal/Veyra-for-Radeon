# Radeon NR material transfer

The second source-anchored layer uses a small network to estimate four
luminance gains and two chroma gains for the change produced by the local
NR model. The shader reuses the samples gathered for tone protection.
The weights carry no spatial coordinates or previous frames. A gain can
only scale an existing signal. For example, the model cannot reconstruct
a reflection hidden by clipping.

## Refit using matched probe captures

Use two runs of the same input through `NrStackQualityProbe` for each
scene. The Radeon run and the reference run must have the same crop and
frame indices. Keep the raw `frameN-{base,input1,neural2}.rgba16f` files
and their JSON sidecars. The script checks that the two base crops agree
exactly and that downsampled inputs agree within 0.001. Use SDR inputs.
No recordings are bundled.

The checked-in weights used Python 3.11, NumPy 2.4.6 and CPU PyTorch 2.15.0.
Run this from the repository root with a fresh output directory.

```sh
python tools/radeon/material/fit.py OUTPUT --indoor IN_AMD IN_REFERENCE --outdoor OUT_AMD OUT_REFERENCE
```

`traces.py` samples 12,000 neighbouring pairs per frame using a fixed seed.
The two clips supply 41 training frames and 6 separate validation frames.
These nearby frames measure fit within two scenes. Evaluate other scenes
and motion separately. The three errors in `validation.json` measure mean
absolute error, mean absolute error in the difference between neighbouring
samples and root mean square error, in square-root RGB scaled by 255.
They describe the model before the runtime limits on shadows and highlights.

Copy the selected `NrMaterialWeights.hlsli` to `shaders/`, rebuild the
shaders, and run `veyra_nr_stack_refine_gpu_tests` with the compiled
`NrStackRefine.dxil` path and `veyra_nr_hold_motion_gpu_tests --4k`.
The player loads compiled shaders and needs no Python environment.
