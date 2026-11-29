// Vendor-independent SDR -> HDR expansion. Linear BT.709 SDR input and linear
// BT.709 scRGB output (1 = 80 nits). No frame-dependent exposure or history.
cbuffer Settings : register(b0) {
    uint width, height;
    float contrast, saturation, middleGray, peakNits;
    float2 unused;
};
Texture2D<float4> source : register(t0);
RWTexture2D<float4> destination : register(u0);
static const float3 luminance709 = float3(.2126, .7152, .0722);
static const float grayPivot = .21404114048223255; // sRGB code .5 in linear light

// A monotone inverse tone curve with three independent anchors: black, the
// middle-gray control at encoded 50% gray, and SDR white at peakNits. In the old
// power-then-shoulder mapping, lowering contrast also lowered white to ~440 nits
// at contrast100/peak1000, while high contrast clipped highlights prematurely.
// The two shape parameters describe measured neutral-ramp control sweeps; they
// do not depend on scene content, a captured picture, or a per-frame histogram.
float mapLuminance(float y, float exponent, float shoulder, float coefficient) {
    float value = middleGray * pow(max(y / grayPivot, 0.0), exponent);
    value *= (1.0 - coefficient * pow(grayPivot, shoulder)) /
             max(1.0 - coefficient * pow(max(y, 0.0), shoulder), 1e-6);
    return min(value, peakNits);
}
[numthreads(16,16,1)]
void main(uint3 p : SV_DispatchThreadID) {
    if (p.x >= width || p.y >= height) return;
    float4 original = source[p.xy];
    float3 rgb = all(isfinite(original.rgb)) ? saturate(original.rgb) : 0;
    float y = dot(rgb, luminance709);
    float exponent = .563 + .004232 * contrast;
    float ratio = peakNits / middleGray * pow(grayPivot, exponent);
    float shoulder = max(.25, .85 + .0055 * contrast + .000015 * contrast * contrast
        + .27 * log2((middleGray / peakNits) / .044));
    // At high gray/low peak, the coefficient becomes negative. Bound the
    // shoulder slope analytically so that the curve stays increasing over the
    // complete valid control range, including gray100/peak400/contrast200.
    if (ratio < 1.0)
        shoulder = min(shoulder, .98 * exponent * (1.0 - pow(grayPivot, exponent)) / (1.0 - ratio));
    float coefficient = (ratio - 1.0) / (ratio - pow(grayPivot, shoulder));
    // Averaging gain is useful only where gain increases with luminance. With
    // high gray / low peak, the shoulder can instead compress gain: filtering
    // it can make a brighter pixel become darker beside white neighbors.
    // The logarithmic slope is monotone, so its interval minimum is at one of
    // the endpoints. Fade this policy by controls, never by frame contents.
    float slopeAt = coefficient >= 0 ? .45 : 1.0;
    float powered = pow(slopeAt, shoulder);
    float minimumElasticity = exponent + coefficient * shoulder * powered / (1.0 - coefficient * powered);
    float guideAllowance = smoothstep(1.0, 1.1, minimumElasticity);

    float guide = y;
    // Filter only the amplification guide. Original RGB detail is retained;
    // dissimilar edges cannot contribute. Luminance, rather than max(R,G,B),
    // prevents a saturated red/blue channel from being treated as white light.
    [branch] if (y > .45 && guideAllowance > 0) {
        float sum = 4.0 * y, weightSum = 4.0;
        float tolerance = .01 + .04 * y;
        [unroll] for (int dy = -1; dy <= 1; ++dy)
            [unroll] for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                int2 q = clamp(int2(p.xy) + int2(dx,dy), int2(0,0), int2(width,height)-1);
                float3 sample = source[q].rgb;
                float neighbor = all(isfinite(sample)) ? dot(saturate(sample), luminance709) : y;
                float range = saturate(1.0 - abs(neighbor - y) / tolerance);
                float weight = (dx == 0 || dy == 0 ? 2.0 : 1.0) * range * range;
                sum += neighbor * weight;
                weightSum += weight;
            }
        // Fade the guide in continuously; a hard enable threshold could make
        // a pixel flicker when it moves across the boundary next to a gradient.
        guide = lerp(y, sum / weightSum, smoothstep(.45, .55, y) * guideAllowance);
    }
    float gain = mapLuminance(guide, exponent, shoulder, coefficient) / max(guide, 1e-7);
    gain = min(gain, peakNits / max(y, 1e-7));
    float grayNits = y * gain;
    float3 chromaNits = (rgb - y) * gain;
    float chromaScale = saturation / 75.0;
    float low = min(chromaNits.r, min(chromaNits.g, chromaNits.b));
    float high = max(chromaNits.r, max(chromaNits.g, chromaNits.b));
    // Saturation changes chroma only. Gamut compression toward neutral retains
    // luminance and hue; per-channel clipping used to change both brightness
    // and skin color at elevated saturation settings.
    if (low < 0) chromaScale = min(chromaScale, grayNits / -low);
    if (high > 0) chromaScale = min(chromaScale, (peakNits - grayNits) / high);
    destination[p.xy] = float4(max(grayNits + chromaNits * max(chromaScale, 0), 0) / 80.0, original.a);
}
