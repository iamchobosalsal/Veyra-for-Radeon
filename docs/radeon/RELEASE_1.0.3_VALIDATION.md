# Radeon 1.0.3 NR validation

Windows x64, AMD Radeon RX 9070 XT. Replays used the same recorded 3840 × 2160 SDR inputs, three Small NR layers at 1920 × 1080 in the default style, manual NR correction off, and RIFE 2×. The 2-layer comparison disabled the third node in that saved chain. The screen-space indirect lighting experiment was off for both measurements.

## What changed on screen

In the outdoor sequence, adding a third layer used to make a broad bright patch on the shoulder. Its average positive luma increase above the 2-layer output fell from 1.84 to 0.99 on an 8-bit scale. These values are medians across sampled real frames after smoothing luma in a fixed shoulder region. They measure the light added by the third layer on this subject.

The comparison included 64 source frames each outdoors and indoors, a 24-frame pan and a four-frame sky sample. For each sequence RIFE produced one intermediate frame between each adjacent pair. All 308 published 2-layer frames, including the intermediates, matched the locally tested texture build immediately before the 3-layer adjustment. The GPU regression also checked narrow texture contrast, existing highlights and negative shading.

The player check loaded a saved three-layer configuration and started playback with the old indirect-light preference present. The removed control was absent. Independent package checks use the packaged player, shaders and models. [Previous release validation](RELEASE_1.0.2_VALIDATION.md)
