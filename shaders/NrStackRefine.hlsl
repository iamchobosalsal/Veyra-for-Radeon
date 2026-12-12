// Keep the first pair's learned reconstruction and filter recursive changes
// against each subsequent layer's input. Layer 1 bypasses this pass.
#include "NrMaterialWeights.hlsli"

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
    float ThreeLayerFinish;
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

static const float3 lumaWeights = float3(.2126, .7152, .0722);

// Fit the model's signed contrast against captured contrast around this pixel.
// A dropped or reversed feature gives a small slope. A lighting offset shared
// by the samples gives a slope of one, even in a deep shadow.
float lostContrast(float2 moments) {
    float gain = moments.y / max(moments.x, 1e-5);
    return smoothstep(.0015, .010, moments.x) * (1 - smoothstep(.45, .95, gain));
}

float3 surfaceLight(int2 position, int2 extent, float3 reference, out float3 sourceOffset, inout float contextLight) {
    int2 folded = abs(position);
    int2 q = max(0, min(folded, 2 * (extent - 1) - folded));
    float3 before = perceptual(inputImage[q].rgb);
    float3 after = perceptual(neuralImage[q].rgb);
    sourceOffset = 0;
    if (!all(isfinite(before)) || !all(isfinite(after))) return 0;
    float3 distance = before - reference;
    contextLight += min(.40, dot(before, lumaWeights));
    float w = 1.0 / (1.0 + dot(distance, distance) / (.12 * .12));
    sourceOffset = w * distance;
    float y = dot(after - before, lumaWeights);
    return float3(w * y, w, w * y * y);
}

// Separate the broad shift common to neighbouring pixels from local model
// detail. A source-colour range weight keeps sky from bleeding across a wire
// or a face into its background. Work in approximately display-uniform RGB so
// the treatment also applies in shadows, before the existing temporal filter.
float3 retainSourceTone(int2 p, int2 extent, float3 source, float3 neural) {
    float3 reference = perceptual(source);
    float3 model = perceptual(neural);
    float3 sum = 0;
    float sourceVariation = 0;
    float changeSquared = 0;
    float3 sourceDetail = 0;
    // Axial neighbours relative to the centre, in source and reconstructed luma.
    float2 axialSum = 0, axialMin = 0, axialMax = 0;
    float2 neighbourRange = float2(1e9, -1e9);
    float2 fineMoments = 0, wideMoments = 0;
    float centerChange = dot(model - reference, lumaWeights);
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
            float sourceContrast = dot(distance, lumaWeights);
            float modelContrast = sourceContrast + lightChange - centerChange;
            fineMoments += spatial * sourceContrast * float2(sourceContrast, modelContrast);
            if (x != 0 || y != 0) {
                neighbourRange = float2(min(neighbourRange.x, sourceContrast),
                                        max(neighbourRange.y, sourceContrast));
            }
            if (abs(x) + abs(y) == 1) {
                float2 offset = float2(sourceContrast, modelContrast);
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
        int2(15, 15), int2(-15, -15), int2(15, -15), int2(-15, 15)
    };
    float2 nearRing = float2(localLuma, 1.0);
    float3 farRing = 0;
    float3 nearSource = 0;
    float farSourceLight = 0;
    float2 materialMass = 0;
    float2 lobes = 0;
    float preceding = 0;
    float contextLight = 0;
    [unroll] for (int i = 0; i < 8; ++i) {
        // Reflect around the outermost texel so the ring does not collapse
        // onto one edge pixel and bias fine alternating texture there.
        float3 nearOffset, farOffset;
        float3 nearLight = surfaceLight(p + ring[i], extent, reference, nearOffset, contextLight);
        float3 farLight = surfaceLight(p + 2 * ring[i], extent, reference, farOffset, contextLight);
        // Both contrasts carry the same range weight. A different surface on
        // the far side of a silhouette has little influence on this fit.
        float sourceContrast = dot(nearOffset, lumaWeights);
        float modelContrast = sourceContrast + nearLight.x - nearLight.y * centerChange;
        wideMoments += sourceContrast * float2(sourceContrast, modelContrast);
        nearRing += nearLight.xy;
        farRing += farLight;
        // A shadow changes brightness even on a single material. Broaden the
        // range for estimating its illumination; the model denoiser still
        // uses its original, tighter bilateral range.
        float2 weights = float2(nearLight.y, farLight.y);
        float2 broaden = rcp(.22 + .78 * weights);
        materialMass += weights * broaden;
        nearSource += nearOffset * broaden.x;
        farSourceLight += dot(farOffset, lumaWeights) * broaden.y;
        float side = dot(nearOffset, lumaWeights) * broaden.x;
        if ((i & 1) != 0)
            lobes += max(0, min(float2(side, -side), float2(preceding, -preceding)));
        preceding = side;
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
    // Opposite offsets on the same surface must agree: a flat panel beside a
    // bright window has no lobe, while a curved cheek or paint reflection does.
    // Both neighbourhoods were already read to guide the neural reconstruction.
    nearSource /= max(materialMass.x, 1e-5);
    farSourceLight /= max(materialMass.y, 1e-5);
    lobes *= 2 / max(materialMass.x, 1e-5);
    float nearSourceLight = dot(nearSource, lumaWeights);
    float2 support = max(0, min(float2(nearSourceLight, -nearSourceLight),
                                float2(farSourceLight, -farSourceLight)));
    lobes = min(lobes, support);
    float sourceY = dot(reference, lumaWeights);
    float fidelity = smoothstep(.0005, .009, dot(abs(delta), lumaWeights));
    float graded = smoothstep(.0008, .010, span.x);
    float materialWeight = SourceToneWeight * fidelity * graded *
        smoothstep(.65, 2.50, min(materialMass.x, materialMass.y)) *
        smoothstep(.008, .065, sourceY) * (1 - smoothstep(.86, .99, sourceY));

    // Estimate the diffuse colour beneath any reflection. Strength varies
    // continuously with relative chroma, including on darker complexions.
    // A soft, warm surface spreads incoming light across a penumbra. Apply
    // that change along its albedo so pores, markings and hue stay in place.
    float3 albedo = max(0, reference + .55 * nearSource);
    float albedoY = dot(albedo, lumaWeights);
    float warmth = (albedo.r - albedo.b) / (albedoY + .045);
    float red = (albedo.r - albedo.g) / (albedoY + .045);
    float diffuse = smoothstep(.035, .18, warmth) * smoothstep(.012, .075, red)
                  * (1 - smoothstep(.68, 1.25, warmth));
    float signedWrap = .72 * nearSourceLight + .28 * farSourceLight;
    float shadow = max(0, -dot(result - reference, lumaWeights));
    float fill = diffuse * min(.067, 1.10 * max(signedWrap, 0) + .75 * shadow)
               * (1 - smoothstep(.35, .74, sourceY));
    float roll = diffuse * min(.034, .56 * max(-signedWrap, 0)) * smoothstep(.13, .48, sourceY);

    // Paint carries its own colour in the diffuse term and the reflected
    // environment's colour in the specular term. A common RGB excess on a
    // supported crest is a reflection. A saturated decal or one-pixel glint
    // cannot establish one. Fade the addition before display white.
    float neutralExcess = max(0, -max(nearSource.r, max(nearSource.g, nearSource.b)));
    float reflection = min(lobes.y, neutralExcess);
    float specular = (1 - .85 * diffuse) * min(.057, 1.35 * reflection)
                   * smoothstep(.07, .30, sourceY) * (1 - smoothstep(.63, .94, sourceY));
    float bevel = 1 - smoothstep(.060, .145, span.x);
    float3 diffuseTint = albedo / max(albedoY, .035);
    float3 reflectedTint = clamp(-nearSource / max(-nearSourceLight, .008), .55, 1.45);
    float3 material = materialWeight * ((fill - roll) * diffuseTint * (.32 + .68 * bevel)
                                      + specular * reflectedTint * bevel);
    if (all(reference >= 0) && all(reference <= 1)) {
        float lower = min(0, -min(result.r, min(result.g, result.b)));
        float upper = max(0, 1 - max(result.r, max(result.g, result.b)));
        result += clamp(material, lower, upper);
    }
    float floorRoom = max(0, min(result.r, min(result.g, result.b)));
    float ceilingRoom = max(0, 1 - max(result.r, max(result.g, result.b)));
    result += clamp(lift, -floorRoom, ceilingRoom);
    // Repeated inference can paint over a pupil or a strand crossing a cheek.
    // Give the captured feature priority only where the two images disagree
    // on its shape. Both fits reuse samples from this same source frame.
    // An isolated speck surrounded by equal samples is not a resolved contour.
    float supportAroundCenter = smoothstep(.010, .045, neighbourRange.y - neighbourRange.x);
    float restore = SourceToneWeight * supportAroundCenter *
                    max(lostContrast(fineMoments), lostContrast(wideMoments));
    result = lerp(result, reference, restore);

    // The second pass is the only one with the unmodified capture as its
    // guide. Recover shadow contrast here, once, before the motion filter.
    // Use patch energy rather than pixel equality: a matching texel inside
    // an active region must not intermittently punch a hole in the fill.
    if (all(source == neural) && changeSquared == 0) return source;
    // Saturated paint can have low luma despite a well-lit colour channel.
    // On diffuse surfaces, let the surroundings guide exposure under warm light.
    float peak = max(reference.r, max(reference.g, reference.b));
    float lightLevel = lerp(peak, max(sourceY, albedoY), .80 * diffuse);
    float shadowWeight = SourceToneWeight * (1 - smoothstep(.075, .31, lightLevel));
    float activity = smoothstep(0, .00000025, changeSquared / max(mass, 1.0));
    // A dark strand or crease in daylight should retain its depth. The two
    // surface guides estimate incident light without a frame-wide exposure
    // adjustment when the camera pans past a lamp.
    float surround = sourceY + .5 * (nearSourceLight + farSourceLight);
    float exposure = shadowWeight * activity * smoothstep(.023, .105, sourceY)
                   * (1 - .85 * smoothstep(.095, .195, surround));
    float3 tint = clamp(reference / max(sourceY, .01), .48, 1.52);
    // Preserve the falloff across a lit cheek. Only accentuate relief
    // supported by opposite neighbours at both radii, never a lone edge.
    float shape = clamp(lobes.y - lobes.x, -.035, .035);
    float bounce = .100 * sourceY / (max(sourceY, 0) + .075);
    float3 reflected = (bounce + .32 * shape) * lerp(1, tint, .78);
    float3 anchor = lerp(result, reference, .72 * shadowWeight);
    float3 guarded = anchor + exposure * min(reflected, max(0, 1 - anchor));

    // Work from the raw pair, before the stain limiter. A broad filter alone
    // attenuates some useful material cues (stubble, reflected light under
    // tinted glass). Predict independent gains for the four spatial bands of
    // the learned luminance change and the two bands of its chroma change.
    // All sixteen inputs come from the existing current-frame gathers.
    float3 rawDelta = perceptual(neural) - reference;
    float detailY = dot(sourceDetail, lumaWeights) / max(mass, 1.0);
    float4 a = float4(2 * sourceY - 1, 6 * (reference.r - sourceY),
                      6 * (reference.b - sourceY), 12 * centerChange);
    float4 b = float4(40 * detailY, 36 * sourceVariation / max(mass, 1.0),
                      45 * (centerChange - localLuma), 45 * scatterNear);
    float4 c = float4(16 * nearSourceLight, 16 * farSourceLight,
                      26 * (localLuma - nearLuma), 20 * (nearLuma - farLuma));
    float4 d = float4(12 * farLuma, 20 * scatter, 24 * (rawDelta.rb - centerChange));
    float4 gain;
    float2 colour;
    nrMaterialGains(clamp(a, -3, 3), clamp(b, -3, 3), clamp(c, -3, 3), clamp(d, -3, 3), gain, colour);
    float4 levels = float4(centerChange - localLuma, localLuma - nearLuma,
                           nearLuma - farLuma, farLuma);
    float3 baseChroma = broad - localLuma;
    float3 fineChroma = rawDelta - centerChange - baseChroma;
    float3 transfer = dot(levels, gain) + .78 * colour.x * fineChroma + .60 * colour.y * baseChroma;

    // A flat cast, a single strong edge or an unlit patch is not evidence
    // of a new surface. Keep existing tone, eye and shadow protection there.
    float variation = scatterNear + scatter + abs(inward) + abs(outward);
    float shapeSupport = smoothstep(.0006, .006, variation);
    float textureSupport = smoothstep(.001, .010, sourceVariation / max(mass, 1.0)
                                         + .12 * (abs(nearSourceLight) + abs(farSourceLight)));
    // A lit subject can carry very dark local features. Use the soft surround
    // to tell a shadow within a face from a genuinely dark frame.
    float sceneLevel = .0625 * contextLight;
    float presence = smoothstep(.125, .227, max(sceneLevel, surround))
                   * smoothstep(.045, .125, sourceY) * (1 - smoothstep(.82, .98, sourceY));
    float blend = SourceToneWeight * shapeSupport * textureSupport * presence * (1 - restore);
    // Limit unsupported shifts of an entire panel. Dark contours can carry
    // more contrast than a flat reflective surface without pumping the light.
    float flat = 1 - smoothstep(.006, .026, sourceVariation / max(mass, 1.0));
    float diffuseDetail = diffuse * (1 - .65 * flat);
    float3 correctionRGB = transfer - (guarded - reference);
    float lightDelta = dot(correctionRGB, lumaWeights);
    // Preserve the learned slope across a surface. A common offset seen
    // at both radii carries little shape and can fluctuate on blurred frames.
    float broadOffset = clamp(wideCommon, min(0, lightDelta), max(0, lightDelta));
    float3 chromaDelta = clamp(correctionRGB - lightDelta, -.022, .022);
    lightDelta -= .58 * broadOffset * (1 - falloff * coherence);
    float shadowLimit = lerp(.016, .085, diffuseDetail) + .20 * abs(nearSourceLight);
    float crestLimit = lerp(.009, .041, diffuseDetail) + .26 * max(0, -nearSourceLight);
    float shaped = clamp(lightDelta, -shadowLimit, crestLimit);
    float3 target = guarded + shaped + chromaDelta * (1 - .57 * flat);
    // Reduce low-contrast patches switching between full and zero transfer.
    blend *= .64 + .36 * smoothstep(.008, .028, sourceVariation / max(mass, 1.0));
    return toLinear(lerp(guarded, saturate(target), blend));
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
        // A later layer sees an already relit image. Broad residuals across
        // a silhouette can otherwise repaint its shaded side in the next pass.
        change *= lerp(.08, 1, smoothstep(.105, .36, dot(original, luma)));

        if (ThreeLayerFinish > 0) {
            // Estimate the next Small pass from the filtered third residual.
            // Matched 2/3/4 replays show that the luminance slope recurs
            // more consistently than the chroma shift. Fade in dark scenes
            // and taper bright reflections as they approach display white.
            float level = dot(original, luma);
            float dy = dot(change, luma);
            float lit = smoothstep(.11, .24, level);
            float highlight = smoothstep(.33, .70, level);
            float down = .81 - .19 * smoothstep(.008, .042, -dy) + .08 * highlight;
            float up = lerp(.99, .66, highlight);
            float slope = min(0, dy) * down + max(0, dy) * up;
            float tint = lerp(.36, .71, smoothstep(.20, .63, level));
            float3 extra = clamp(slope, -.039, .043) + clamp(tint * (change - dy), -.014, .014);
            // Only spend headroom still available after the normal third pass.
            float3 resolved = original + change;
            extra = clamp(extra, -max(0, resolved), max(0, 1 - resolved));
            change += saturate(ThreeLayerFinish) * lit * extra;
        }
    }
    // Exact whole-image identity, including signed HDR and thin lines.
    if(all(change==0)){refinedImage[id.xy]=source;return;}
    refinedImage[id.xy]=float4(toLinear(original+change),source.a);
}
