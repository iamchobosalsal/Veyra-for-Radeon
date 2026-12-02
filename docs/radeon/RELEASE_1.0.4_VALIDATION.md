# Radeon 1.0.4 validation

## 4K game replay

The timing comparison used a 3840 × 2160 game recording at 30 fps, three NR layers, RIFE 2X and a 240 Hz output on an RX 9070 XT. Both builds used the same recorded frames, settings and replay clock. Runs alternated in A/B/B/A order. Each run measured source timestamps from 4 seconds up to 16 seconds after warmup. Each build contributed 720 real and 720 generated frames.

The baseline was the preceding local build with the same image processing. The timing change advances the display request for a ready frame pair on a high-refresh output. Times below run from source-frame arrival in Veyra to the return of its DXGI Present call. Measuring stick-to-screen latency would additionally require a timestamped input and an optical display measurement.

| App timing | Baseline | Revised |
| --- | ---: | ---: |
| Real frame, median | 47.915 ms | 47.209 ms |
| Real frame, 95th percentile | 48.148 ms | 47.735 ms |
| Generated frame, median | 31.257 ms | 30.795 ms |
| Absolute error in the interval between displayed frames, 95th percentile | 0.187 ms | 0.647 ms |
| Intervals longer than 25 ms | 0 | 0 |

Frame spacing varied slightly more under the earlier presentation schedule. A separate run with NR 3 and frame generation off produced 30 fps and a median real-frame time of 24.598 ms.

## Image checks

The quality pass used 4K SDR still and moving footage. On the sampled face and car regions, the final edge adjustment raised contrast along edges already present in the source by about 1.0–1.4% in two- and three-layer tests. Smooth painted surfaces and skin were also checked for residual variation. These observations apply to the tested scenes.

To check whether presentation timing changed the image, eight consecutive 4K source frames from the game recording were processed with NR 3 and RIFE 2X. All eight real outputs and seven generated outputs matched the preceding quality build byte for byte in full-frame RGBA8 readback.

The presentation worker suite passed 190 checks. The gameplay recordings and local capture settings are used only for validation.
