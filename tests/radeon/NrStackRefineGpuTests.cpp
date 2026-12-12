// SPDX-License-Identifier: GPL-3.0-only
// Analytic contracts on the real shader; waits/readbacks are diagnostic only.
#include "FgProbeSupport.h"
#include <limits>
#include <string_view>
int main(int argc,char** argv){try{
    require(argc==2||argc==3,"usage: test NrStackRefine.dxil [benchmark|benchmark-source]");
    const bool benchmark=argc==3;
    const bool sourceBenchmark=benchmark&&std::string_view(argv[2])=="benchmark-source";
    Host host;StateTracker states;const unsigned w=benchmark?1920:177,h=benchmark?1080:113;
    auto input=makeTexture(host.device.Get(),w,h,DXGI_FORMAT_R32G32B32A32_FLOAT,false);
    auto neural=makeTexture(host.device.Get(),w,h,DXGI_FORMAT_R32G32B32A32_FLOAT,false);
    auto output=makeTexture(host.device.Get(),w,h,DXGI_FORMAT_R32G32B32A32_FLOAT,true);
    Transfer uploadInput(host,input.Get(),16,true),uploadNeural(host,neural.Get(),16,true),read(host,output.Get(),16,false);
    std::ifstream file(argv[1],std::ios::binary);std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)),{});
    ComputePass pass;require(pass.create(host.device.Get(),code,3,2,1),"pass");
    makeSrv(host.device.Get(),input.Get(),DXGI_FORMAT_R32G32B32A32_FLOAT,cpuHandleOf(pass,0));
    makeSrv(host.device.Get(),neural.Get(),DXGI_FORMAT_R32G32B32A32_FLOAT,cpuHandleOf(pass,1));
    makeUav(host.device.Get(),output.Get(),DXGI_FORMAT_R32G32B32A32_FLOAT,cpuHandleOf(pass,2));
    auto image=[&](auto sample){
        std::vector<float> data(w*h*4);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            const auto rgb=sample(x,y);auto* p=data.data()+(y*w+x)*4;
            std::copy(rgb.begin(),rgb.end(),p);p[3]=.375f;
        }return data;
    };
    auto run=[&](const auto& a,const auto& b,bool preserveReconstruction=false,float sourceToneWeight=0,bool limitHighlights=false,float finish=0){
        uploadInput.write(a.data());uploadNeural.write(b.data());host.begin();
        states.transition(host.list.Get(),input.Get(),D3D12_RESOURCE_STATE_COPY_DEST);uploadInput.copy(host.list.Get(),input.Get(),true);
        states.transition(host.list.Get(),neural.Get(),D3D12_RESOURCE_STATE_COPY_DEST);uploadNeural.copy(host.list.Get(),neural.Get(),true);
        states.transition(host.list.Get(),input.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        states.transition(host.list.Get(),neural.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        states.transition(host.list.Get(),output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        std::array<float,8> policy{};const uint32_t preserve=preserveReconstruction?1u:0u;memcpy(policy.data(),&preserve,sizeof(preserve));
        policy[1]=sourceToneWeight;
        const uint32_t limit=limitHighlights?1u:0u;
        memcpy(&policy[2],&limit,sizeof(limit));
        policy[3]=finish;
        pass.bind(host.list.Get(),policy.data(),gpuHandleOf(pass,0).ptr,gpuHandleOf(pass,2).ptr);
        host.list->Dispatch((w+15)/16,(h+15)/16,1);states.uavBarrier(host.list.Get(),output.Get());
        states.transition(host.list.Get(),output.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);read.copy(host.list.Get(),output.Get(),false);host.complete();
        const auto bytes=read.read();std::vector<float> result(w*h*4);memcpy(result.data(),bytes.data(),bytes.size());
        for(size_t i=0;i<result.size();++i){require(std::isfinite(result[i]),"nonfinite output");if(i%4==3)require(result[i]==.375f,"alpha changed");}
        return result;
    };
    if(benchmark){
        auto a=image([](unsigned x,unsigned y){return std::array{.1f+.0001f*x,.2f+.0001f*y,.3f};});
        auto b=image([](unsigned x,unsigned y){return std::array{.3f+.0002f*x,.1f+.0001f*y,.2f};});
        run(a,b,sourceBenchmark,sourceBenchmark?1.f:0.f); // warm-up; uploads and readback are outside the timestamps
        std::array<float,8> policy{};
        if(sourceBenchmark){
            const uint32_t preserve=1;
            std::memcpy(policy.data(),&preserve,sizeof(preserve));
            policy[1]=1.f;
        }
        ComPtr<ID3D12QueryHeap> heap;D3D12_QUERY_HEAP_DESC desc{};desc.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP;desc.Count=2;
        hr(host.device->CreateQueryHeap(&desc,IID_PPV_ARGS(&heap)),"benchmark query heap");
        UINT64 frequency=0;hr(host.queue->GetTimestampFrequency(&frequency),"timestamp frequency");
        for(unsigned batch=0;batch<5;++batch){
            host.begin();states.transition(host.list.Get(),output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            pass.bind(host.list.Get(),policy.data(),gpuHandleOf(pass,0).ptr,gpuHandleOf(pass,2).ptr);
            host.list->EndQuery(heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
            for(unsigned i=0;i<8;++i){host.list->Dispatch((w+15)/16,(h+15)/16,1);states.uavBarrier(host.list.Get(),output.Get());}
            host.list->EndQuery(heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
            host.list->ResolveQueryData(heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,read.resource.Get(),0);host.complete();
            UINT64* timestamps=nullptr;hr(read.resource->Map(0,nullptr,reinterpret_cast<void**>(&timestamps)),"timestamp map");
            std::cout<<"SHADER_GPU_MS "<<double(timestamps[1]-timestamps[0])*1000/frequency/8<<'\n';
            read.resource->Unmap(0,nullptr);
        }return 0;
    }
    const auto identity=image([](unsigned x,unsigned y){return std::array{(x==y||x==2*y)?3.f:.04f,-.15f,.8f};});
    require(run(identity,identity)==identity,"identity/thin-line/signed-HDR changed");
    std::cout<<"PASS exact identity, thin lines, HDR and partial thread groups\n";
    const auto flat=image([](unsigned,unsigned){return std::array{.16f,.16f,.16f};});
    const auto change=image([](unsigned,unsigned){return std::array{.36f,-.25f,4.f};});
    auto result=run(flat,change);
    for(size_t i=0;i<result.size();++i)require(std::abs(result[i]-change[i])<2e-5f,"lighting/color/HDR reconstruction removed");
    std::cout<<"PASS new model lighting/color retained (not first-layer bypass)\n";
    const auto noise=image([](unsigned x,unsigned y){float v=.6f+((x+y)%2?.1f:-.1f);return std::array{v*v,v*v,v*v};});
    const auto detail=image([](unsigned x,unsigned y){float v=.4f+((x+y)%2?.025f:-.025f);return std::array{v*v,v*v,v*v};});
    // A second learned pass is allowed to remove fine grain from skin while
    // changing the broad lighting. The old spatial guard preserved the input
    // grain here, rejecting the model's denoising merely for being smoother.
    const auto cleaned=image([](unsigned,unsigned){return std::array{.36f,.25f,.16f};});
    const auto cleanedResult=run(detail,cleaned,true);
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const auto* p=cleanedResult.data()+(y*w+x)*4;
        require(std::abs(p[0]-.36f)<1e-6f&&std::abs(p[1]-.25f)<1e-6f&&std::abs(p[2]-.16f)<1e-6f,
                "two-layer reconstruction vetoed learned denoising or lighting");
    }
    require(run(identity,identity,true)==identity,"reconstruction policy changed identity, signed HDR or landmarks");
    std::cout<<"PASS two-layer learned denoising and relighting survive, including partial groups\n";
    // The same policy must retain useful new cloth/surface contrast, not just
    // denoise. A broad model tone change and a 40% aligned detail gain must both
    // survive; temporal filtering later decides whether a change is stable.
    const auto richer=image([](unsigned x,unsigned){float v=.6f+.035f*std::sin(x*6.28318530718f/16);return std::array{v*v,v*v,v*v};});
    const auto originalSurface=image([](unsigned x,unsigned){float v=.4f+.025f*std::sin(x*6.28318530718f/16);return std::array{v*v,v*v,v*v};});
    // A later pass adds the same broad shine to a textured surface. It must
    // still contribute locally supported detail without clipping original light.
    const auto repeated=run(originalSurface,richer,false,0,true);
    const auto legacy=run(originalSurface,richer);
    float shine=0,unlimited=0,texture=0,legacyTexture=0;
    for(unsigned x=40;x<136;++x){
        const unsigned i=((h/2)*w+x)*4;
        const float wave=std::sin(x*6.28318530718f/16);
        const float next=std::sqrt(repeated[i]),old=std::sqrt(legacy[i]);
        shine+=next-std::sqrt(originalSurface[i]);unlimited+=old-std::sqrt(originalSurface[i]);
        texture+=next*wave;legacyTexture+=old*wave;
    }
    require(shine>0 && shine<.30f*unlimited,"recursive broad shine survived on the midtones");
    require(texture>.90f*legacyTexture,"recursive highlight control erased fabric texture");
    require(run(richer,originalSurface,false,0,true)==run(richer,originalSurface),"recursive highlight control changed negative shading");
    require(run(identity,identity,false,0,true)==identity,"existing highlights or dark marks changed");
    std::cout<<"PASS repeated broad highlights bounded with source detail and dark shading retained\n";
    // Predict the next pass from a spatially varying third residual. An
    // exposure shift alone cannot match both sides of this surface.
    auto neutral = [&](float v) {
        return image([=](unsigned,unsigned){return std::array{v*v,v*v,v*v};});
    };
    const auto reliefInput = neutral(.45f);
    const auto reliefModel = image([](unsigned x,unsigned) {
        const float v=x<88?.425f:.480f;
        return std::array{v*v,v*v,v*v};
    });
    const auto third=run(reliefInput,reliefModel,false,0,true);
    const auto half=run(reliefInput,reliefModel,false,0,true,.5f);
    const auto finish=run(reliefInput,reliefModel,false,0,true,1);
    for (unsigned x : {16u,160u}) {
        const unsigned i=((h/2)*w+x)*4;
        float a=std::sqrt(third[i]), b=std::sqrt(half[i]), c=std::sqrt(finish[i]);
        const float ratio=(c-a)/(a-.45f);
        require(ratio>.50f && ratio<1.05f,"unexpected final material response");
        require(std::abs(b-.5f*(a+c))<.0001f,"material strength did not fade continuously");
    }
    require(run(identity,identity,false,0,true,1)==identity,"three-layer identity changed");
    require(run(flat,change,false,0,false,1)==result,"unlimited path inherited SDR finish");
    require(run(noise,cleaned,true,0,true,1)==cleaned,"earlier layer received final correction");
    const auto shadowInput=neutral(.095f), shade=neutral(.050f);
    require(run(shadowInput,shade,false,0,true,1)==run(shadowInput,shade,false,0,true),"extra shadow darkening");
    const auto white=neutral(1.f), bright=neutral(.99f);
    const auto crest=run(bright,white,false,0,true,1);
    for (float v:crest) require(v>=0.f && v<=1.f,"extra highlight outside SDR");
    std::cout<<"PASS three-layer relief, strength, shadow and range limits\n";
    const auto richerResult=run(originalSurface,richer,true);
    double requestedEnergy=0,publishedEnergy=0;
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const double wave=std::sin(x*6.28318530718/16);
        requestedEnergy+=.035*wave*wave;
        publishedEnergy+=(std::sqrt(richerResult[(y*w+x)*4])-.6)*wave;
    }
    require(publishedEnergy/requestedEnergy>.99&&publishedEnergy/requestedEnergy<1.01,"two-layer surface reconstruction gain was constrained");
    auto corrupt=cleaned;corrupt[(7*w+5)*4]=std::numeric_limits<float>::quiet_NaN();
    const auto guarded=run(detail,corrupt,true);
    for(unsigned c=0;c<4;++c)require(guarded[(7*w+5)*4+c]==detail[(7*w+5)*4+c],"invalid neural sample was not replaced by source");
    std::cout<<"PASS two-layer surface detail retained and invalid neural samples contained\n";
    const auto sky=image([](unsigned,unsigned){return std::array{.12f,.18f,.30f};});
    const auto washed=image([](unsigned,unsigned){return std::array{.16f,.17f,.18f};});
    const auto restored=run(sky,washed,true,1);
    for(size_t i=0;i<restored.size();i+=4){
        const float blueSpread=std::sqrt(restored[i+2])-std::sqrt(restored[i]);
        require(blueSpread>.85f*(std::sqrt(.30f)-std::sqrt(.12f)),"broad blue sky lost chroma");
    }
    const auto shaded=image([](unsigned x,unsigned y){
        const float v=.25f+((x+y)%2?.015f:-.015f);
        return std::array{v*v,v*v,v*v};
    });
    const auto shadedSource=image([](unsigned x,unsigned y){
        const float v=.4f+((x+y)%2?.015f:-.015f);
        return std::array{v*v,v*v,v*v};
    });
    const auto shadowDetail=run(shadedSource,shaded,true,1);
    const size_t center=(w*20+20)*4;
    const float dark=std::sqrt(shadowDetail[center]),light=std::sqrt(shadowDetail[center+4]);
    require((dark+light)*.5f>.35f&&std::abs(light-dark-.030f)<.0001f,
            "shadow tone or fine model detail lost");
    require(run(sky,sky,true,1)==sky,"source-tone policy changed identity");
    std::cout<<"PASS broad SDR colour and shadow tone retained with fine source detail\n";
    // A dim face under a streetlight, a dark eye and a black background.
    // A second inference loses the eye, then a later one darkens the lit side.
    auto nightScene = [&](bool reconstructed) {
        return image([&](unsigned x, unsigned y) {
            const bool eye = x >= 74 && x < 86 && y >= 51 && y < 60;
            const float level = x < 24 ? 0.f : reconstructed ? .060f : eye ? .045f : .085f;
            return std::array{level*level, level*level, level*level};
        });
    };
    const auto night = nightScene(false);
    require(run(night,night,true,1)==night,"night identity changed");
    const auto nightPair = run(night,nightScene(true),true,1);
    const auto nightThird = run(nightPair,nightScene(true),false,0,true);
    const size_t pupil = (55*w+80)*4, cheek = (55*w+100)*4;
    const float lit = std::sqrt(nightPair[cheek]);
    require(nightPair[(55*w+10)*4]==0.f && lit>.105f && lit<.152f,
            "dark surface was crushed or its black background lifted");
    require(lit-std::sqrt(nightPair[pupil])>.04f,"shadow fill flattened the eye");
    require(std::sqrt(nightThird[cheek])>lit-.016f,"third layer repainted low-light shading");
    std::cout<<"PASS night contrast and later-layer shadow protection\n";
    // Over a smooth captured surface, a second inference can add dark and
    // coloured flecks. Compare its output with the same broad light and no
    // flecks. A real source edge in the middle of the panel must survive.
    const auto panelLevel=[&](unsigned x,unsigned y){
        return .35f+.0002f*float(y)+(x>=w/2?.12f:0.f);
    };
    const auto panel=image([&](unsigned x,unsigned y){
        const float s=panelLevel(x,y);return std::array{s*s,s*s,s*s};
    });
    const auto evenLight=image([&](unsigned x,unsigned y){
        const float v=panelLevel(x,y)+.04f;return std::array{v*v,v*v,v*v};
    });
    const auto mottled=image([&](unsigned x,unsigned y){
        const float v=panelLevel(x,y)+.04f;
        const float spot=.035f*std::cos(x*6.2831853f/9.f)*std::cos(y*6.2831853f/11.f);
        return std::array{(v+spot)*(v+spot),(v+.65f*spot)*(v+.65f*spot),(v-.4f*spot)*(v-.4f*spot)};
    });
    const auto cleanPanel=run(panel,evenLight,true,1);
    const auto guardedPanel=run(panel,mottled,true,1);
    double addedEnergy=0,remainingEnergy=0;
    for(unsigned y=20;y<h-20;++y)for(unsigned x=20;x<w/2-15;++x){
        for(unsigned c=0;c<3;++c){
            const unsigned i=(y*w+x)*4+c;
            const float added=std::sqrt(mottled[i])-std::sqrt(evenLight[i]);
            const float remaining=std::sqrt(guardedPanel[i])-std::sqrt(cleanPanel[i]);
            addedEnergy+=added*added;remainingEnergy+=remaining*remaining;
        }
    }
    require(remainingEnergy<.25*addedEnergy,"second layer added blotches to a smooth source");
    const unsigned edge=(w*(h/2)+w/2)*4;
    require(std::sqrt(cleanPanel[edge])-std::sqrt(cleanPanel[edge-4])>.115f,
            "surface filtering softened the captured panel edge");
    std::cout<<"PASS shaded surface rejects added luma and colour blotches with its edge retained\n";
    // An antialiased trim edge has two intermediate samples. Only these
    // shoulders should gain contrast. A one-pixel glint has no shoulder.
    for(bool vertical:{false,true}){
        const unsigned mid=(vertical?w:h)/2;
        auto trim=[&](float offset){
            return image([&](unsigned x,unsigned y){
                const unsigned pos=vertical?x:y;
                float v=.32f;
                if(pos==mid-16||pos>mid)v=.52f;
                else if(pos==mid-1)v=.36f;
                else if(pos==mid)v=.48f;
                v+=offset;
                return std::array{v*v,(v+.03f)*(v+.03f),(v-.02f)*(v-.02f)};
            });
        };
        const auto inputTrim=trim(0);
        const auto outputTrim=run(inputTrim,trim(.04f),true,1);
        const unsigned length=vertical?w:h;
        for(unsigned pos=0;pos<length;++pos){
            const unsigned i=(vertical?(h/2)*w+pos:pos*w+w/2)*4;
            for(unsigned c=0;c<3;++c){
                const float change=std::sqrt(outputTrim[i+c])-std::sqrt(inputTrim[i+c])-.01f;
                if(pos==mid-1||pos==mid){
                    const float outward=pos==mid?change:-change;
                    require(outward>.002f&&outward<.0081f,"trim edge gain missing or excessive");
                }else require(std::abs(change)<.0001f,"halo or added glint on a flat trim surface");
            }
        }
    }
    std::cout<<"PASS small trim contrast gain without halo or glint amplification\n";
    // A cheek highlight and a nearby soft crease sit on the same lighting
    // offset. Preserve both local changes while correcting the common offset.
    const auto shaped = image([](unsigned x, unsigned y) {
        const auto lobe = [=](float centerX) {
            float dx = float(x) - centerX, dy = float(y) - 55.f;
            return std::exp(-(dx*dx + dy*dy) / (2.f*7.f*7.f));
        };
        float v = .42f + .06f * (lobe(56.f) - lobe(108.f));
        return std::array{v*v, v*v, v*v};
    });
    const auto portrait = run(flat, shaped, true, 1);
    const auto level = [&](unsigned x) { return std::sqrt(portrait[(55*w+x)*4]); };
    require(std::abs(level(16) - .405f) < .001f, "uniform lighting cast on a local surface");
    require(level(56) - level(16) > .036f && level(16) - level(108) > .036f,
            "source-tone correction flattened a model highlight or crease");
    std::cout<<"PASS local SDR highlights and creases survive broad colour correction\n";
    const auto shoulder=image([](unsigned x,unsigned y){
        float dx=float(x)-94.f,dy=float(y)-56.f;
        float v=.42f+.065f*std::exp(-(dx*dx+dy*dy)/(2.f*20.f*20.f));
        return std::array{v*v,v*v,v*v};
    });
    const auto shoulderLight=run(flat,shoulder,true,1);
    const float shoulderContrast=std::sqrt(shoulderLight[(56*w+94)*4])
                                -std::sqrt(shoulderLight[(56*w+15)*4]);
    require(shoulderContrast>.038f,"broad surface highlight flattened with ambient cast");
    std::cout<<"PASS broad SDR surface highlight contrast="<<shoulderContrast<<'\n';
    // Give the model the same neutral offset everywhere. Only the captured
    // curvature and colour can distinguish the soft diffuse patch from the
    // reflection; a global grade would give all three the same response.
    auto materialScene = [&](bool paint, float offset) {
        return image([&](unsigned x, unsigned y) {
            auto lobe = [&](float cx) {
                const float dx = float(x) - cx, dy = float(y) - 56.f;
                return std::exp(-(dx*dx + dy*dy) / (2.f*13.f*13.f));
            };
            const float light = .115f * (lobe(118.f) - lobe(55.f));
            const float r = (paint ? .18f : .42f) + light + offset;
            const float g = (paint ? .30f : .32f) + light + offset;
            const float b = (paint ? .46f : .27f) + light + offset;
            return std::array{r*r,g*g,b*b};
        });
    };
    for (bool paint : {false,true}) {
        const auto src = materialScene(paint,0);
        const auto output = run(src,materialScene(paint,.022f),true,1);
        auto response = [&](unsigned x, unsigned y) {
            const size_t i = (y*w+x)*4;
            return std::sqrt(output[i+1]) - std::sqrt(src[i+1]);
        };
        const float ambient = response(7,6);
        const float shade = response(61,57) - ambient;
        const float peak = response(124,57) - ambient;
        std::cout<<"MATERIAL paint="<<paint<<" shadow="<<shade<<" crest="<<peak<<'\n';
        if (paint) {
            require(peak>.006f && peak<.065f,"paint lost the supported reflection or added excessive gloss");
            require(std::abs(shade)<.006f,"paint acquired a diffuse shadow wash");
        } else {
            require(shade>.009f && shade<.075f,"diffuse shadow fill missing or excessive");
            require(peak<-.003f && peak>-.045f,"soft diffuse crest did not roll off");
        }
    }
    // A textured surface with a directional specular band. Both inputs have
    // the same mean. A tone-only adjustment cannot recover this contrast.
    auto directional = [&](float amplitude, float phase) {
        return image([&](unsigned x,unsigned y) {
            float bevel = std::sin((float(x)+phase)*6.2831853f/32.f);
            float grain = .009f*std::cos((float(x+y)+phase)*6.2831853f/6.f);
            float v = amplitude*bevel + grain;
            return std::array{(.49f+v)*(.49f+v),(.38f+v)*(.38f+v),(.30f+v)*(.30f+v)};
        });
    };
    const auto glints = run(directional(.036f,0),directional(.073f,0),true,1);
    const auto moved = run(directional(.036f,1),directional(.073f,1),true,1);
    float meanGreen=0, relief=0, drift=0;
    for(unsigned x=48;x<112;++x) {
        unsigned i=(w*55+x)*4+1;
        float g=std::sqrt(glints[i]);
        meanGreen+=g/64.f;
        relief+=g*std::sin(float(x)*6.2831853f/32.f)/32.f;
        drift=std::max(drift,std::abs(moved[i]-glints[i+4]));
    }
    std::cout<<"MATERIAL relief="<<relief<<" mean="<<meanGreen<<" drift="<<drift<<'\n';
    require(relief>.050f && relief<.085f,"directional reflection lost or overdriven");
    require(std::abs(meanGreen-.38f)<.010f,"material detail changed overall exposure");
    require(drift<1e-5f,"material response changed across a one-pixel shift");
    std::cout<<"PASS material relief, exposure and translation\n";
    // A narrow light strip interrupted by a dark pupil has structure on both
    // sides. A second model can paint them almost the same colour in shadow.
    auto eyeChart = [&](bool model, unsigned shift) {
        return image([&](unsigned x, unsigned y) {
            float dx = float(x) - 84.f - shift, dy = float(y) - 56.f;
            float mark = (std::abs(dx) <= 14 && std::abs(dy) <= 3) ? .105f : 0.f;
            if (dx*dx + dy*dy < 13.f) mark -= .165f;
            if (dx == 32 && dy == 0) mark = .12f;
            float v = model ? .27f + .12f*mark : .24f + mark;
            return std::array{v*v,v*v,v*v};
        });
    };
    auto renderEye = [&](unsigned shift) {
        return run(eyeChart(false,shift), eyeChart(true,shift), true, 1);
    };
    const auto eye = renderEye(0);
    const auto shiftedEye = renderEye(1);
    auto eyeLevel = [&](unsigned x) { return std::sqrt(eye[(56*w+x)*4]); };
    float eyeContrast = eyeLevel(91) - eyeLevel(84);
    float isolatedSpeck = eyeLevel(116) - eyeLevel(125);
    std::cout << "CONTOUR eye=" << eyeContrast << " isolated=" << isolatedSpeck << '\n';
    require(eyeContrast > .115f, "stack erased the captured dark-to-light landmark");
    require(isolatedSpeck < .75f*.12f, "landmark protection restored an isolated noise sample");
    for (unsigned y=43; y<h-43; ++y) for (unsigned x=44; x<w-43; ++x) {
        require(std::abs(eye[(y*w+x-1)*4]-shiftedEye[(y*w+x)*4])<1e-6f,
                "source-anchored landmark drifted across tile boundaries");
    }
    // Fourfold contrast is an adversarial reconstruction, unlike the modest
    // aligned enhancement below. Bound it instead of requiring all new detail
    // to be removed: retain >=80% of existing contrast and reject >=5/6 of
    // the excessive added amplitude. Unsupported speckle on a flat input must
    // lose >=90% of its amplitude. These are distinct quality contracts.
    for(bool textured:{false,true}){
        result=run(textured?detail:flat,noise);
        float minAmplitude=1, maxAmplitude=-1, mean=0; unsigned count=0;
        for(unsigned y=33;y<h-33;++y)for(unsigned x=33;x<w-33;++x){
            const float p=std::sqrt(std::max(0.f,result[(y*w+x)*4]));
            const float amplitude=(p-.6f)*((x+y)%2?1.f:-1.f);
            minAmplitude=std::min(minAmplitude,amplitude);
            maxAmplitude=std::max(maxAmplitude,amplitude);mean+=p;++count;
        }
        require(std::abs(mean/count-.6f)<.002f,"speckle constraint changed the broad tone shift");
        if(textured){
            require(minAmplitude>=.020f-1e-4f,"excessive reconstruction erased existing texture");
            require(maxAmplitude<=.0375f+1e-4f,"fourfold recursive contrast was not constrained");
        }else require(std::max(std::abs(minAmplitude),std::abs(maxAmplitude))<=.010f+1e-4f,"unsupported neural speckle survives on flat input");
        std::cout<<"PASS excessive contrast constrained textured="<<textured<<" amplitudeRange="<<minAmplitude<<'/'<<maxAmplitude<<'\n';
    }
    // An aligned 15-25% reconstruction gain is useful new structure, not noise.
    // Preserve >=70% of the requested ADDITIONAL amplitude, while bounding
    // overshoot and retaining the tone change. A blanket low-pass of the delta
    // fails this contract even though it perfectly preserves the first layer.
    // Several periods and orientations avoid fitting one checkerboard pattern.
    for(unsigned period:{8u,16u,32u})for(float gain:{1.15f,1.25f})for(bool diagonal:{false,true}){
        auto wave=[&](unsigned x,unsigned y){return std::sin((float(x)+(diagonal?float(y)*.75f:0.f))*6.28318530718f/period);};
        const auto before=image([&](unsigned x,unsigned y){float v=.4f+.025f*wave(x,y);return std::array{v*v,v*v,v*v};});
        const auto after=image([&](unsigned x,unsigned y){float v=.6f+.025f*gain*wave(x,y);return std::array{v*v,v*v,v*v};});
        const auto r=run(before,after);
        double sx=0,sy=0,sxx=0,sxy=0,syy=0,n=0;
        for(unsigned y=33;y<h-33;++y)for(unsigned x=33;x<w-33;++x){
            const double s=wave(x,y),v=std::sqrt(std::max(0.f,r[(y*w+x)*4]));
            sx+=s;sy+=v;sxx+=s*s;sxy+=s*v;syy+=v*v;n+=1;
        }
        const double variance=sxx-sx*sx/n;
        const double amplitude=(sxy-sx*sy/n)/variance;
        const double center=(sy-amplitude*sx)/n;
        const double ratio=amplitude/.025;
        const double retainedAddition=(ratio-1)/(gain-1);
        const double unexplained=std::sqrt(std::max(0.,(syy-sy*sy/n-amplitude*amplitude*variance)/n));
        require(retainedAddition>=.70,"coherent second-pass detail improvement was suppressed");
        require(retainedAddition<=1.15,"coherent detail gain overshot the requested improvement");
        require(std::abs(center-.6)<.002,"coherent reconstruction lost the broad tone shift");
        require(unexplained<.002,"coherent reconstruction acquired visible spatial modulation");
        std::cout<<"PASS useful new structure period="<<period<<" gain="<<gain<<" diagonal="<<diagonal<<" retainedAddition="<<retainedAddition<<" residual="<<unexplained<<'\n';
    }
    const auto smooth=image([](unsigned,unsigned){return std::array{.36f,.36f,.36f};});
    result=run(detail,smooth);
    float retained=0;
    for(unsigned y=33;y<h-33;++y)for(unsigned x=33;x<w-33;++x){
        const float d=std::sqrt(result[(y*w+x)*4])-.6f;
        require(d*((x+y)%2?1.f:-1.f)>.020f,"source texture erased or inverted by the next layer");
        retained+=std::abs(d);
    }
    std::cout<<"PASS existing fine structure survives a flat next-layer result amplitude="<<retained/((w-66)*(h-66))<<'\n';
    const auto inverted=image([](unsigned x,unsigned y){float v=.6f+((x+y)%2?-.1f:.1f);return std::array{v*v,v*v,v*v};});
    result=run(detail,inverted);
    for(unsigned y=33;y<h-33;++y)for(unsigned x=33;x<w-33;++x){
        const float d=std::sqrt(result[(y*w+x)*4])-.6f;
        require(d*((x+y)%2?1.f:-1.f)>.020f,"inverted neural detail flattened source structure");
    }
    std::cout<<"PASS contradictory neural texture cannot erase source structure\n";
    // The previous tiny filter passes checkerboard tests but erases broader
    // hair/cloth/face structure. Test independent sinusoidal landmarks at
    // 16 and 32 pixels, both flattened and contradicted by the next model.
    for(unsigned period:{16u,32u})for(bool opposite:{false,true}){
        const auto pattern=image([&](unsigned x,unsigned){float v=.4f+.025f*std::sin(x*6.28318530718f/period);return std::array{v*v,v*v,v*v};});
        const auto next=image([&](unsigned x,unsigned){float v=.6f-(opposite?.06f:0.f)*std::sin(x*6.28318530718f/period);return std::array{v*v,v*v,v*v};});
        const auto r=run(pattern,next);float amplitude=0,energy=0;
        for(unsigned x=33;x<w-33;++x){float s=std::sin(x*6.28318530718f/period);amplitude+=(std::sqrt(r[((h/2)*w+x)*4])-.6f)*s;energy+=.025f*s*s;}
        const float ratio=amplitude/energy;
        if(!opposite)require(ratio>.8f,"mid-scale structure erased by next layer");
        if(opposite)require(ratio>.6f,"contradictory neural structure displaced source landmarks");
        std::cout<<"PASS mid-scale structure period="<<period<<" opposite="<<opposite<<" amplitudeRatio="<<ratio<<'\n';
    }
    // Coarsening can remain positively correlated because broad lighting is
    // unchanged: the second result loses fine texture while quadrupling the
    // coarser pattern. Independent frequency projections must catch this;
    // whole-neighborhood luminance correlation alone is not sufficient.
    const auto mixed=image([&](unsigned x,unsigned){
        float v=.35f+.001f*x+.025f*std::sin(x*6.28318530718f/8)+.015f*std::sin(x*6.28318530718f/32);
        return std::array{v*v,v*v,v*v};
    });
    const auto coarse=image([&](unsigned x,unsigned){
        float v=.55f+.001f*x+.005f*std::sin(x*6.28318530718f/8)+.060f*std::sin(x*6.28318530718f/32);
        return std::array{v*v,v*v,v*v};
    });
    const auto coarsened=run(mixed,coarse);
    // Three complete 32-pixel periods: orthogonal frequency projections, with
    // the known ramp/tone removed. Keep >=70% of fine contrast and reject >=5/6
    // of the excessive coarse amplitude added by this adversarial result.
    double fineAmplitude=0,coarseAmplitude=0;unsigned frequencySamples=0;
    for(unsigned y=33;y<h-33;++y)for(unsigned x=40;x<136;++x){
        const double v=std::sqrt(std::max(0.f,coarsened[(y*w+x)*4]))-(.55+.001*x);
        fineAmplitude+=v*std::sin(x*6.28318530718/8);
        coarseAmplitude+=v*std::sin(x*6.28318530718/32);++frequencySamples;
    }
    fineAmplitude*=2./frequencySamples;coarseAmplitude*=2./frequencySamples;
    require(fineAmplitude>=.0175,"coarse neural reconstruction erased fine texture under correlated lighting");
    require(coarseAmplitude<=.0225+1e-4,"correlated lighting hid excessive coarse neural texture");
    std::cout<<"PASS correlated coarsening constrained fineAmplitude="<<fineAmplitude<<" coarseAmplitude="<<coarseAmplitude<<'\n';
    // A displaced narrow landmark is not a contrast improvement. The old line
    // must retain >=75% of its contrast and a new ghost at the displaced
    // position must stay below 25% of it, while accepting the broad tone shift.
    // This checks actual location, independently of the confidence formula.
    const unsigned oldX=w/2-4,newX=oldX+5;
    const auto line=image([&](unsigned x,unsigned){float v=.4f+(x>=oldX&&x<oldX+2?.10f:0.f);return std::array{v*v,v*v,v*v};});
    const auto movedLine=image([&](unsigned x,unsigned){float v=.6f+(x>=newX&&x<newX+2?.10f:0.f);return std::array{v*v,v*v,v*v};});
    const auto edgeResult=run(line,movedLine);
    double oldContrast=0,newContrast=0;unsigned edgeCount=0;
    for(unsigned y=33;y<h-33;++y){
        auto sample=[&](unsigned x){return std::sqrt(std::max(0.f,edgeResult[(y*w+x)*4]));};
        const float background=(sample(oldX-8)+sample(newX+9))*.5f;
        oldContrast+=(sample(oldX)+sample(oldX+1))*.5f-background;
        newContrast+=(sample(newX)+sample(newX+1))*.5f-background;++edgeCount;
    }
    oldContrast/=edgeCount;newContrast/=edgeCount;
    require(oldContrast>=.075,"second pass displaced an existing narrow landmark");
    require(std::abs(newContrast)<=.025,"second pass added a displaced ghost landmark");
    std::cout<<"PASS displaced landmark constrained oldContrast="<<oldContrast<<" ghostContrast="<<newContrast<<'\n';
    // A translated input pair must translate the result without history or
    // thread-group seams, including displacements not divisible by 16.
    auto shifted=image([&](unsigned x,unsigned y){auto p=identity.data()+(y*w+(x?x-1:0))*4;return std::array{p[0],p[1],p[2]};});
    auto varied=image([](unsigned x,unsigned y){return std::array{.2f+.001f*x,.3f+.002f*y,.4f};});
    auto variedShift=image([&](unsigned x,unsigned y){auto p=varied.data()+(y*w+(x?x-1:0))*4;return std::array{p[0],p[1],p[2]};});
    auto a=run(identity,varied),b=run(shifted,variedShift);
    float worst=0;
    for(unsigned y=33;y<h-33;++y)for(unsigned x=34;x<w-33;++x)for(unsigned c=0;c<3;++c)
        worst=std::max(worst,std::abs(a[(y*w+x-1)*4+c]-b[(y*w+x)*4+c]));
    require(worst<1e-6f,"translation/group seam mismatch");
    std::cout<<"PASS one-pixel translation error="<<worst<<'\n';return 0;
}catch(const std::exception& e){std::cerr<<"FAILED "<<e.what()<<'\n';return 1;}}
