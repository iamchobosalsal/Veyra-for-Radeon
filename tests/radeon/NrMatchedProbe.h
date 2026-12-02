// Offline replay only. Load the saved chain through the production codec.
// Never write the source profile, open a capture device, or change user settings.
#include <chrono>
#include "veyra/engine/PresetLibrary.h"
#include "veyra/pipeline/FramePacket.h"
inline int matchedMain(int argc,wchar_t** argv) {
    require(argc==11||argc==12,"--matched profile source4k.nv12 output frames x y width height runtimeRoot dumpEvery [publishedPrefixLayers]");
    const bool publishedOnly=argc==12;
    // Zero replays the same capture and FG stages with all NR layers bypassed.
    const unsigned prefix=publishedOnly?std::stoul(argv[11]):2;
    require(prefix<=engine::kMaxNrInstances,"unsupported NR prefix");
    const auto profile=std::filesystem::absolute(argv[1]),input=std::filesystem::absolute(argv[2]),out=std::filesystem::absolute(argv[3]);
    const unsigned frames=std::stoul(argv[4]),every=std::stoul(argv[10]);
    constexpr unsigned w=3840,h=2160;
    Crop crop{unsigned(std::stoul(argv[5])),unsigned(std::stoul(argv[6])),unsigned(std::stoul(argv[7])),unsigned(std::stoul(argv[8])),w,h};
    require(frames&&every&&crop.w&&crop.h&&crop.x+crop.w<=w&&crop.y+crop.h<=h,"invalid replay dimensions");
    require(std::filesystem::exists(profile/L"chain-session.v1.vfg.output-controls"),"frozen profile missing");
    require(std::filesystem::file_size(input)==uint64_t(w)*h*3/2*frames,"NV12 input length mismatch");
    require(!std::filesystem::exists(out),"refusing to reuse replay output");std::filesystem::create_directories(out);
    engine::EnhancementSettings settings;auto session=engine::ChainSession::initial(settings);
    engine::ChainSessionStore store(profile/L"chain-session.v1");require(store.load(session),"saved chain load failed");
    auto& configuration=session.configurations[size_t(session.active)];
    if(publishedOnly){
        unsigned active=0;
        for(unsigned i=0;i<configuration.chain.nodeCount;++i){
            auto& node=configuration.chain.nodes[i];
            if(node.type==engine::EffectType::NrEnhance&&node.enabled&&++active>prefix)node.enabled=false;
        }
        require(active>=prefix,"saved chain has too few enabled NR layers");
    }
    configuration.apply(settings);
    require(settings.validate().empty(),"saved settings invalid");
    // Round-trip receipt is written only to this diagnostic directory.
    engine::ChainSessionStore receipt(out/L"loaded-session");require(receipt.save(session),"settings receipt failed");
    auto order=engine::runtimeOrder(configuration.chain);
    engine::StageRequest request;request.nr=settings.nr;request.sr=settings.sr;request.fg=settings.multiplier>1;request.fgMultiplier=settings.multiplier;
    request.width=w;request.height=h;request.nvidiaAdapter=false;request.amdNr=true;request.uncompressedSource=true;request.nodeOrder=order?&*order:nullptr;
    pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
    desc.runtimeAbsPath=std::filesystem::absolute(argv[9]).wstring();desc.highQualityPresentation=true;
    // The frozen live session is NV12 SDR. Color defaults below reproduce its
    // logged capture contract, independently of the fixture container metadata.
    desc.rgbInput=false;desc.hdrInput=false;desc.hdrOutput=false;
    require(desc.fixedExecutionPlanError.empty(),"saved chain execution plan failed");
    const bool expectNr=prefix!=0;
    const unsigned layers=desc.enableNr?unsigned(desc.nrLayersModel.size()):0;
    require(layers==prefix&&desc.enableNr==expectNr&&desc.enableFg&&desc.fgMultiplier==2,"saved NR and FG stages mismatch");
    require(!desc.convertVideoHdr()&&desc.workWidth==w&&desc.workHeight==h,"saved SDR output mismatch");
    if(!publishedOnly){
        require(!desc.enableSr&&desc.nrHoldStrength==.8f,"frozen baseline stage mismatch");
        require(!desc.color.enabled&&!desc.nrLayersTemporal[0]&&!desc.nrLayersTemporal[1],"frozen baseline effect mismatch");
        require(desc.flowWidth==1920&&desc.flowHeight==1080,"frozen flow resolution mismatch");
    }
    Logger::instance().openFile((out/L"engine.log").wstring());Logger::instance().setConsoleEnabled(false);
    wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);pipeline::amdhip::setPreflightExecutable(exe);gfx::requestGpuPriority(gfx::GpuPriority::Normal);
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status=Status::Ok;gfx::DeviceContextDesc device;
    require(ctx.initialize(device,status)&&ctx.adapter().vendorId==0x1002&&ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),8,status),"AMD replay device");
    pipeline::EnhanceGraph graph(ctx,ring);require(graph.initialize(desc)&&graph.createViews(),"matched graph init");
    require(graph.nrCreated()==expectNr&&graph.fgCreated()&&graph.nrLayerCount()==layers,"saved backends unavailable");
    AVFrame* frame=av_frame_alloc();require(frame,"frame allocation");frame->format=AV_PIX_FMT_NV12;frame->width=w;frame->height=h;
    require(av_frame_get_buffer(frame,32)>=0,"frame buffer");
    pipeline::ColorDescription color;color.pixelFormat=pipeline::SourcePixelFormat::NV12;color.range=pipeline::ColorRange::Limited;
    color.matrix=pipeline::YuvMatrix::BT709;color.transfer=pipeline::TransferFunction::SRGB;color.primaries=pipeline::ColorPrimaries::BT709;
    color.rangeAssumed=color.matrixAssumed=color.transferAssumed=color.primariesAssumed=true;color.preserveSdrCodeValues=true;
    std::ifstream source(input,std::ios::binary);std::ofstream observations(out/L"observations.jsonl");
    uint64_t realCount=0,generatedCount=0;
    for(unsigned f=0;f<frames;++f){
        for(unsigned plane=0;plane<2;++plane)for(unsigned y=0;y<(plane?h/2:h);++y)source.read(reinterpret_cast<char*>(frame->data[plane]+size_t(y)*frame->linesize[plane]),w);
        require(bool(source),"NV12 fixture read");pipeline::EnhanceGraph::FrameOutputs result;
        const auto graphStart=std::chrono::steady_clock::now();
        require(graph.process(frame,f*1000./30,f==0,result,f+1,&color)&&ring.waitIdle()&&graph.resolveGeneration(result),"matched graph process");
        const double graphMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-graphStart).count();
        require(result.batch.count==(f?2u:1u),"matched RIFE output count");const auto prefix="frame"+std::to_string(f);
        for(unsigned i=0;i<result.batch.count;++i){const auto& item=result.batch.frames[i];require(item.lease&&item.lease->ready(),"output lease");
            const bool generated=item.kind==pipeline::FrameKind::Generated;if(generated)++generatedCount;else ++realCount;
            if(f%every==0){const auto name=generated?"generated":"real";dump(ctx,ring,graph,item.lease->texture.Get(),out/(prefix+"-"+name+".rgba8"),crop);}
        }
        if(!publishedOnly&&f%every==0){
            dump(ctx,ring,graph,graph.diagnosticNrBase(),out/(prefix+"-base.rgba16f"),crop);
            for(unsigned i=0;i<layers;++i){const auto n=std::to_string(i+1);
                dump(ctx,ring,graph,graph.diagnosticNrLayerInput(i),out/(prefix+"-input"+n+".rgba16f"),crop);
                dump(ctx,ring,graph,graph.diagnosticNrLayerNeural(i),out/(prefix+"-neural"+n+".rgba16f"),crop);
                dump(ctx,ring,graph,graph.diagnosticNrLayerOutput(i),out/(prefix+"-layer"+n+".rgba16f"),crop);
            }
            if(graph.flowResource())dump(ctx,ring,graph,graph.flowResource(),out/(prefix+"-flow.rg16f"),crop);
        }
        observations<<"{\"frame\":"<<f<<",\"batch\":"<<result.batch.count<<",\"nrEvaluations\":"<<graph.metrics().nrEvaluateCount<<",\"graphCompletionMs\":"<<graphMs<<"}\n";
        if(f%8==0)std::cout<<"MATCHED_FRAME "<<f<<std::endl;
    }
    require(graph.metrics().nrEvaluateCount==uint64_t(frames)*layers&&realCount==frames&&generatedCount==frames-1,"matched accounting");
    av_frame_free(&frame);ring.drainQueue();graph.shutdown();
    std::cout<<"MATCHED_PASS frames="<<frames<<" real="<<realCount<<" generated="<<generatedCount<<" layers="<<layers<<" hold="<<desc.nrHoldStrength<<" preserveSdrCodes=1"<<std::endl;
    return 0;
}
