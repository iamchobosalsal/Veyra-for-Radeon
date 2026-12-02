// Keep the first pair's learned reconstruction and filter recursive changes
// against each subsequent layer's input. Layer 1 bypasses this pass.
Texture2D<float4> inputImage : register(t0);
Texture2D<float4> neuralImage : register(t1);
RWTexture2D<float4> refinedImage : register(u0);
cbuffer ReconstructionPolicy : register(b0) {
    // The two-layer path keeps the model's learned denoising, surface shading
    // and detail. The following motion-guided residual pass can stabilise those
    // changes without vetoing all spatial differences from the first layer.
    uint PreserveReconstruction;
    float SourceToneWeight;
    uint LimitHighlights;
};

// Separable radius-32 Gaussian (sigma 12), in signed square-root RGB. Blurring
// only the neural CHANGE preserves the input, rather than blurring the image.
// The broad phase reuses a 16x80 tile in five row batches. Subsequent phases
// reuse the allocations for 38x38 luma, 34x34 high-pass and 18x18 confidence.
// 32,688 bytes shared memory; one dispatch, no history, resource or CPU wait.
groupshared float3 deltaTile[1444];
groupshared float3 horizontal[1280];
float3 perceptual(float3 v) { return sign(v)*sqrt(abs(v)); }
float3 toLinear(float3 v) { return sign(v)*v*v; }
float weight(int i) { return exp(-float(i*i)*(1.0/288.0)); }

float3 surfaceLight(int2 position, int2 extent, float3 reference) {
    int2 folded = abs(position);
    int2 q = max(0, min(folded, 2 * (extent - 1) - folded));
    float3 before = perceptual(inputImage[q].rgb);
    float3 after = perceptual(neuralImage[q].rgb);
    if (!all(isfinite(before)) || !all(isfinite(after))) return 0;
    float3 distance = before - reference;
    float w = 1.0 / (1.0 + dot(distance, distance) / (.12 * .12));
    float y = dot(after - before, float3(.2126, .7152, .0722));
    return float3(w * y, w, w * y * y);
}

// Separate the broad shift common to neighbouring pixels from local model
// detail. A source-colour range weight keeps sky from bleeding across a wire
// or a face into its background. Work in approximately display-uniform RGB so
// the treatment also applies in shadows, before the existing temporal filter.
float3 retainSourceTone(int2 p, int2 extent, float3 source, float3 neural) {
    if (all(source == neural)) return neural;
    float3 reference = perceptual(source);
    float3 model = perceptual(neural);
    float3 sum = 0;
    float sourceVariation = 0;
    float changeSquared = 0;
    float3 sourceDetail = 0;
    // Axial neighbours relative to the centre, in source and reconstructed luma.
    float2 axialSum = 0, axialMin = 0, axialMax = 0;
    const float3 lumaWeights = float3(.2126, .7152, .0722);
    float mass = 0;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            int step = x != 0 && y != 0 ? 5 : 3;
            int2 q = clamp(p + step * int2(x, y), int2(0, 0), extent - 1);
            float3 before = perceptual(inputImage[q].rgb);
            float3 after = perceptual(neuralImage[q].rgb);
            if (!all(isfinite(before)) || !all(isfinite(after))) continue;
            float3 distance = before - reference;
            float spatial = (x == 0 ? 2.0 : 1.0) * (y == 0 ? 2.0 : 1.0);
            float w = spatial / (1.0 + dot(distance, distance) / (.06 * .06));
            sum += w * (after - before);
            sourceVariation += w * dot(abs(distance), lumaWeights);
            float lightChange = dot(after - before, lumaWeights);
            changeSquared += w * lightChange * lightChange;
            if (abs(x) + abs(y) == 1) {
                float2 offset = float2(dot(distance, lumaWeights), dot(after - model, lumaWeights));
                axialSum += offset;
                axialMin = min(axialMin, offset);
                axialMax = max(axialMax, offset);
            }
            sourceDetail -= w * distance;
            mass += w;
        }
    }
    float3 broad = sum / max(mass, 1.0);
    float localLuma = dot(broad, lumaWeights);

    // A uniform cast extends across a surface. A cheek highlight or the
    // shadow under a brow often does not. Only cancel the part of the luma
    // shift supported farther out, keeping the short colour filter above.
    const int2 ring[8] = {
        int2(21, 0), int2(-21, 0), int2(0, 21), int2(0, -21),
        int2(15, 15), int2(-15, 15), int2(15, -15), int2(-15, -15)
    };
    float2 nearRing = float2(localLuma, 1.0);
    float3 farRing = 0;
    [unroll] for (int i = 0; i < 8; ++i) {
        // Reflect around the outermost texel so the ring does not collapse
        // onto one edge pixel and bias fine alternating texture there.
        nearRing += surfaceLight(p + ring[i], extent, reference).xy;
        farRing += surfaceLight(p + 2 * ring[i], extent, reference);
    }
    float nearLuma = nearRing.x / nearRing.y;
    float farLuma = farRing.x / max(farRing.y, 1e-5);
    float commonLuma = clamp(nearLuma, min(localLuma, 0), max(localLuma, 0));
    // A wide highlight on a cheek or shoulder can fill the inner ring. Keep
    // its falloff only when both rings see a consistent change on this surface.
    float inward = localLuma - nearLuma;
    float outward = nearLuma - farLuma;
    float falloff = smoothstep(.001, .008, min(abs(inward), sign(inward)*outward));
    float scatter = sqrt(max(0, farRing.z / max(farRing.y, 1e-5) - farLuma * farLuma));
    // A distant, small face often shares its outer ring with hair or scenery.
    // Inconsistent outer samples cannot establish a broad illumination level.
    float coherence = abs(outward) / (abs(outward) + scatter + .001);
    float wideCommon = clamp(farLuma, min(commonLuma, 0), max(commonLuma, 0));
    commonLuma = lerp(commonLuma, wideCommon, .65 * falloff * coherence * smoothstep(3, 6, farRing.y));
    float lumaCorrection = lerp(localLuma, commonLuma, .8);
    float3 correction = SourceToneWeight * (.75 * lumaCorrection + .90 * (broad - localLuma));
    float3 delta = model - reference;
    // Keep the local lighting from the learned change. Where the captured
    // surface is smooth, damp short variations in that change before adding
    // it to the original pixel. An eye, decal or panel edge in the source
    // opens the gate for the full reconstruction.
    float smoothSurface = 1 - smoothstep(.009, .038, sourceVariation / max(mass, 1.0));
    float3 detail = delta - broad;
    float3 allowance = .30 * abs(sourceDetail) / max(mass, 1.0);
    // A smooth highlight or crease has the same falloff at both scales.
    // Let it carry a small aligned luma change through the fine-detail filter.
    float surfaceLightDelta = localLuma - nearLuma;
    float falloffLight = .30 * surfaceLightDelta * smoothstep(.014, .035, abs(surfaceLightDelta));
    float fineLight = clamp(dot(detail, lumaWeights), min(falloffLight, 0), max(falloffLight, 0));
    float3 fine = detail - fineLight;
    model -= SourceToneWeight * smoothSurface * (fine - clamp(fine, -allowance, allowance));
    delta = model - reference;
    // Limit tone compensation to the surviving model change in each channel.
    float3 corrected = delta - clamp(correction, min(delta, 0), max(delta, 0));
    // Inconsistent light changes among similar neighbouring colours can also
    // leave a wider stain. Keep strong, smooth lighting gradients and limit
    // this correction to the model's remaining change on each channel.
    float scatterNear = sqrt(max(0, changeSquared / max(mass, 1.0) - localLuma * localLuma));
    float irregular = smoothstep(.20, .70, scatterNear / (abs(surfaceLightDelta) + .003));
    float localStain = .65 * smoothSurface * irregular * surfaceLightDelta * SourceToneWeight;
    float3 result = reference + corrected - clamp(localStain, min(corrected, 0), max(corrected, 0));

    // Steepen only the interior of an edge present in both images. Clamping
    // to neighbouring values gives flat plateaus and isolated glints zero gain.
    float2 shoulder = clamp(-.25 * axialSum, axialMin, axialMax);
    float aligned = clamp(shoulder.y, min(shoulder.x, 0), max(shoulder.x, 0));
    float2 span = axialMax - axialMin;
    float edgeWeight = smoothstep(.06, .155, min(span.x, span.y));
    float limit = min(.007, dot(abs(corrected), lumaWeights));
    float lift = SourceToneWeight * edgeWeight * clamp(.24 * aligned, -limit, limit);
    float floorRoom = max(0, min(result.r, min(result.g, result.b)));
    float ceilingRoom = max(0, 1 - max(result.r, max(result.g, result.b)));
    return toLinear(result + clamp(lift, -floorRoom, ceilingRoom));
}

[numthreads(16,16,1)]
void main(uint3 id:SV_DispatchThreadID,uint3 group:SV_GroupID,
          uint3 tid:SV_GroupThreadID,uint index:SV_GroupIndex) {
    uint w,h;inputImage.GetDimensions(w,h);
    // Uniform branch before any group barrier; every thread takes the same
    // policy, including partial dispatch groups at the image edges.
    if(PreserveReconstruction!=0) {
        if(id.x>=w||id.y>=h)return;
        const float4 source=inputImage[id.xy];
        const float3 reconstruction=neuralImage[id.xy].rgb;
        if (!all(isfinite(reconstruction))) {
            refinedImage[id.xy] = source;
            return;
        }
        float3 rgb = reconstruction;
        if (SourceToneWeight > 0 && all(isfinite(source.rgb)))
            rgb = retainSourceTone(int2(id.xy), int2(w,h), source.rgb, reconstruction);
        refinedImage[id.xy] = float4(rgb,source.a);
        return;
    }
    float norm=0;
    [unroll] for(int k=-32;k<=32;++k)norm+=weight(k);
    [loop] for(uint batch=0;batch<5;++batch) {
        for(uint i=index;i<1280;i+=256) {
            int2 p=int2(group.xy)*16+int2(i%80,batch*16+i/80)-32;
            p=clamp(p,int2(0,0),int2(w,h)-1);
            deltaTile[i]=perceptual(neuralImage[p].rgb)-perceptual(inputImage[p].rgb);
        }
        GroupMemoryBarrierWithGroupSync();
        float3 sum=0;
        [unroll] for(uint x=0;x<65;++x)
            sum+=deltaTile[tid.y*80+tid.x+x]*weight(int(x)-32);
        horizontal[(batch*16+tid.y)*16+tid.x]=sum/norm;
        GroupMemoryBarrierWithGroupSync();
    }

    float3 change=0;
    [unroll] for(uint y=0;y<65;++y)
        change+=horizontal[(tid.y+y)*16+tid.x]*weight(int(y)-32);
    change/=norm;
    // All broad-filter readers finish before the scratch storage is reused.
    GroupMemoryBarrierWithGroupSync();

    // Global luma footprint: group origin + [-11,26] on each axis.
    // Confidence's one-pixel halo needs eight HP pixels at the wide scale,
    // and each HP value needs a further two-pixel luma halo.
    for(uint i=index;i<1444;i+=256) {
        int2 p=int2(group.xy)*16+int2(i%38,i/38)-11;
        p=clamp(p,int2(0,0),int2(w,h)-1);
        float3 luma=float3(0.2126,0.7152,0.0722);
        deltaTile[i]=float3(dot(perceptual(inputImage[p].rgb),luma),
                            dot(perceptual(neuralImage[p].rgb),luma),0);
    }
    GroupMemoryBarrierWithGroupSync();
    // Global high-pass footprint: group origin + [-9,24].
    for(uint i=index;i<1156;i+=256) {
        uint2 p=uint2(i%34,i/34)+2;
        float2 mean=0;
        [unroll] for(uint y=0;y<5;++y) [unroll] for(uint x=0;x<5;++x)
            mean+=deltaTile[(p.y+y-2)*38+p.x+x-2].xy/25.0;
        horizontal[i]=float3(deltaTile[p.y*38+p.x].xy-mean,0);
    }
    GroupMemoryBarrierWithGroupSync();
    // Global confidence footprint: group origin + [-1,16]. The center's
    // coordinate within the HP tile is [8,25]; wide offsets reach [0,33].
    // Every thread participates, including in partial groups at image edges.
    for(uint i=index;i<324;i+=256) {
        float confidence=1;
        int2 p=int2(i%18,i/18)+8;
        [unroll] for(uint scale=0;scale<2;++scale) {
            uint step=scale==0?1:4;
            float2 mean=0,squares=0;float products=0;
            [unroll] for(int y=-2;y<=2;++y) [unroll] for(int x=-2;x<=2;++x) {
                int2 q=p+int2(x,y)*int(step);
                float2 v=horizontal[q.y*34+q.x].xy;
                mean+=v/25.0;squares+=v*v/25.0;products+=v.x*v.y/25.0;
            }
            float2 variance=max(squares-mean*mean,0);
            float covariance=products-mean.x*mean.y;
            float correlation=clamp(covariance/sqrt(max(variance.x*variance.y,1e-20)),-1,1);
            float ratio=sqrt(variance.y/max(variance.x,1e-12));
            float supported=smoothstep(.80,.98,correlation)*smoothstep(.65,.95,ratio)
                           *(1-smoothstep(1.25,1.65,ratio))
                           *smoothstep(.00001,.00005,sqrt(variance.x));
            confidence=min(confidence,supported);
        }
        // The raw luma tile is no longer consumed; reuse its z component.
        deltaTile[i].z=confidence;
    }
    GroupMemoryBarrierWithGroupSync();
    if(id.x>=w||id.y>=h)return;
    float confidence=0;
    [unroll] for(uint y=0;y<3;++y) [unroll] for(uint x=0;x<3;++x) {
        const float wx=x==1?2.0:1.0;
        const float wy=y==1?2.0:1.0;
        confidence+=deltaTile[(tid.y+y)*18+tid.x+x].z*(wx*wy/16.0);
    }
    float4 source=inputImage[id.xy];
    float3 original=perceptual(source.rgb);
    float3 rawChange=perceptual(neuralImage[id.xy].rgb)-original;
    float3 broad=change;
    change+=confidence*(rawChange-change);
    if (LimitHighlights != 0) {
        // A later model can brighten a whole cheek or a fold that already
        // catches light. Limit the positive low-frequency addition in
        // perceptual light, retaining the existing highlight and fine detail.
        const float3 luma=float3(.2126,.7152,.0722);
        float lift=dot(change,luma);
        float broadLift=dot(broad,luma);
        float shoulder=smoothstep(.18,.48,dot(original,luma)+max(lift,0));
        float excess=min(max(broadLift-.004,0),max(lift,0));
        float3 positive=max(change,0);
        change-=positive*(.88*shoulder*excess/max(dot(positive,luma),1e-6));
    }
    // Exact whole-image identity, including signed HDR and thin lines.
    if(all(change==0)){refinedImage[id.xy]=source;return;}
    refinedImage[id.xy]=float4(toLinear(original+change),source.a);
}
