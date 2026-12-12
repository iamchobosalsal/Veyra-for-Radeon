// Output stabiliser (anti-flicker), stage 5 of
// docs/NR_FG_OPTIMIZATION_PLAN_2026-09-29.md.
//
// Independent implementation of the behaviour publicly described by
// DLSS5-Feeder 1.17/1.18's "Output stabiliser": hold the previous output where
// the source has not visibly changed. No code was taken from that project; only
// the described behaviour. See THIRD_PARTY_NOTICES.md.
//
// Deliberate differences from that description, and why:
//   * No reprojection. The plan explicitly excludes it: a wrong motion vector
//     would drag the previous output into a region that did move, which is the
//     ghosting this pass exists to avoid. Regions that moved simply stop
//     holding.
//   * The change test compares the *source* (the image going into NR) against
//     the previous source, not against our own output. Comparing the output
//     with itself would feed the hold back into its own decision and let a held
//     region stay held forever, which is a smear.
Texture2D<float4> Current : register(t0);        // this frame's NR result
Texture2D<float4> PreviousOutput : register(t1); // what we emitted last frame
Texture2D<float4> Base : register(t2);           // this frame's NR input
Texture2D<float4> PreviousBase : register(t3);   // that input one frame ago
RWTexture2D<float4> Output : register(u0);
RWTexture2D<float4> NextBase : register(u1);
cbuffer Settings : register(b0) {
    uint2 Size;      // NR output extent (the dispatch grid)
    uint2 BaseSize;  // source extent; may differ under the realtime NR policy
    float HoldStrength;   // 0 is refused by the host, which skips the dispatch
    float Tolerance;      // relative source-color delta that counts as unchanged
    uint UseHistory;      // 0 on reset: publish current, seed history, hold nothing
};
// Perceptually weighted RGB distance in linear working color. Take absolute
// differences BEFORE reducing: moving detail can have identical box means,
// and different colors can have identical luminance.
float Luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
int2 ClampBase(int2 p) { return clamp(p, int2(0, 0), int2(BaseSize) - int2(1, 1)); }
int2 ClampOutput(int2 p) { return clamp(p, int2(0, 0), int2(Size) - int2(1, 1)); }
// Each 8x8 group also reads a one-pixel border. Neighbouring pixels reuse
// the same source comparisons and the two luminances for patch matching.
groupshared float4 sourceTile[100]; // absolute RGB distance, energy, now Y, previous Y

void loadSource(int index, int2 origin, float2 scale) {
    int2 tilePos = int2(index % 10, index / 10);
    int2 p = origin + tilePos - 1;
    int2 q = ClampOutput(p);
    float4 a = Base.Load(int3(ClampBase(int2((float2(q) + .5) * scale)), 0));
    float3 b = PreviousBase.Load(int3(q, 0)).rgb;
    if (all(tilePos >= 1) && all(tilePos <= 8) && all(p < int2(Size)))
        NextBase[p] = a;
    if (all(isfinite(a.rgb)) && all(isfinite(b))) {
        float energy = max(max(Luma(abs(a.rgb)), Luma(abs(b))), 1e-4);
        sourceTile[index] = float4(Luma(abs(a.rgb - b)), energy, Luma(a.rgb), Luma(b));
    } else {
        sourceTile[index] = float4(1e30, 1, 0, 0);
    }
}

// Compare six source samples with the previous source at the same location
// and one texel away. Only matching texture in both frames can release the
// hold. The previous output is never warped or used to estimate movement.
float translatedPatch(int center, int step, int across) {
    float aligned = 0, stationary = 0, texture = 0;
    [unroll] for (int i = -1; i <= 1; ++i) {
        int row = center + i * across;
        float2 a = sourceTile[row].zw;
        float2 b = sourceTile[row - step].zw;
        float c = sourceTile[row + step].w;
        aligned += abs(a.x - c) + abs(b.x - a.y);
        stationary += abs(a.x - a.y) + abs(b.x - b.y);
        texture += min(abs(a.x - b.x), abs(c - a.y));
    }
    float scale = max(stationary, 1e-6);
    return (1 - smoothstep(.15, .45, aligned / scale)) * smoothstep(.3, .8, 2 * texture / scale);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    int2 p = int2(id.xy);
    float2 scale = float2(BaseSize) / float2(Size);
    if (UseHistory == 0) {
        if (all(p < int2(Size))) {
            NextBase[p] = Base.Load(int3(ClampBase(int2((float2(p) + .5) * scale)), 0));
            Output[p] = Current.Load(int3(p, 0));
        }
        return;
    }
    int2 origin = p - int2(local.xy);
    loadSource(lane, origin, scale);
    if (lane + 64 < 100) loadSource(lane + 64, origin, scale);
    GroupMemoryBarrierWithGroupSync();
    if (any(p >= int2(Size))) return;
    float4 current = Current.Load(int3(p, 0));
    float4 previous = PreviousOutput.Load(int3(p, 0));
    if (!all(isfinite(current)) || !all(isfinite(previous)) || previous.a < .999) {
        Output[p] = current;
        return;
    }
    int center = (int(local.y) + 1) * 10 + int(local.x) + 1;
    float2 centerChange = sourceTile[center].xy;
    float2 patch = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            patch += sourceTile[center + y * 10 + x].xy;
    float change = max(centerChange.x / centerChange.y, patch.x / patch.y);
    // Around the tolerance boundary a single input code can switch a whole
    // material correction in and out. Fade just the residual across that
    // boundary. A genuinely changed source must still publish immediately.
    float edge = max(Tolerance, min(12 * Tolerance, .24));
    if (change > edge) {
        Output[p] = current;
        return;
    }
    float strength = HoldStrength;
    if (centerChange.x > centerChange.y * Tolerance * .15) {
        float horizontal = max(translatedPatch(center, 1, 10), translatedPatch(center, -1, 10));
        float vertical = max(translatedPatch(center, 10, 1), translatedPatch(center, -10, 1));
        strength *= 1 - max(horizontal, vertical);
    }
    if (change > Tolerance) {
        float3 now = Base.Load(int3(ClampBase(int2((float2(p) + .5) * scale)), 0)).rgb;
        float3 prior = PreviousBase.Load(int3(p, 0)).rgb;
        float3 rebased = previous.rgb + (now - prior);
        float room = sqrt(saturate(centerChange.y));
        // Relative change alone is noisy in the dark. Also cap the extension
        // by the approximate display-code change of the source patch.
        float confidence = 1 - smoothstep(Tolerance, edge, change);
        float displayDelta = max(centerChange.x, patch.x / 9) / max(room, .01);
        confidence *= 1 - smoothstep(.022, .054, displayDelta);
        float3 diff = clamp(rebased - current.rgb, -.08 * room, .08 * room);
        // Avoid under/overshooting both observed outputs in any channel.
        float3 candidate = current.rgb + (strength * confidence) * diff;
        Output[p] = float4(clamp(candidate, min(current.rgb, previous.rgb),
                                max(current.rgb, previous.rgb)), current.a);
    } else {
        Output[p] = float4(lerp(current.rgb, previous.rgb, strength), current.a);
    }
}
