# Radeon 1.0.2 validation

Test platform on 2026-11-30 was Windows x64 with AMD integrated graphics and a Radeon RX 9070 XT.

## Recording

Both adapters registered hardware H.264 and HEVC Media Foundation transforms under the same friendly names. Even an enumeration scoped to the rendering adapter returned multiple registrations on this driver. Matching the rendering adapter's device instance before opening the transform selected the RX 9070 XT. The previously failing setup then returned valid codec headers for both formats.

The production live recorder received a moving 3840×2160 test texture and stereo PCM. H.264 and HEVC each generated an MP4 with decodable moving frames and audible-range samples on the 48 kHz AAC audio track. The recorder reported zero dropped frames in both short runs. This test exercises the recording and muxing path with synthetic video and audio. It does not measure sustained capture performance.

## Colour and motion

The initial **맑은 햇빛** look enables grading with temperature −13, yellow saturation −18 and highlights +8. Fresh-profile and restored-profile checks cover startup, a temperature edit and disabling the effect across restart. Personal defaults and the restored chain take precedence over the initial look.

The SDR two-layer NR test covers blue sky chroma, shadow luminance and preservation of a cheek highlight and adjacent crease. The qualified path uses the original input as the broad tone reference for two adjacent, compatible NR layers. RIFE midpoint refinement runs on the SDR interpolation path. Comparisons on a 24-frame night sequence, a 64-frame indoor sequence and a 32-frame outdoor sequence retained all real frames pixel-for-pixel. Repeated stationary frames in the night sequence also matched. Perceived motion quality depends on the input.

The portable release retains the previous distribution's pinned model and dependency inventory. Source and binary archives have separate SHA-256 checksums. [Prior HDR and NR validation](RELEASE_1.0.1_VALIDATION.md)
