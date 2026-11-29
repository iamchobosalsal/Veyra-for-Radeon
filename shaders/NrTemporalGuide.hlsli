#ifndef VEYRA_NR_TEMPORAL_GUIDE
#define VEYRA_NR_TEMPORAL_GUIDE
// Both the full-resolution history and the reduced observation must compare
// colours in the same space. This mapping is bounded and signed for HDR/gamut
// values, with perceptual shadow distance; residuals remain signed linear.
float NrTemporalGuideChannel(float c) {
    float mapped=abs(c)/(1+abs(c));
    return sign(c)*(mapped<=.0031308?12.92*mapped:1.055*pow(mapped,1.0/2.4)-.055);
}
float3 NrTemporalGuide(float3 c) {
    return float3(NrTemporalGuideChannel(c.r),NrTemporalGuideChannel(c.g),NrTemporalGuideChannel(c.b));
}
#endif
