// SPDX-License-Identifier: GPL-3.0-only
// Offline HDR-only comparison: one production SDR ingest, two real GPU paths.
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/ngx/NgxCoreHost.h"
#include "veyra/ngx/TrueHdrBackend.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
extern "C" {
#include <libavutil/frame.h>
}
using namespace veyra;
using namespace veyra::pipeline;
namespace {
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
struct Crop {unsigned x,y,w,h;};
std::string jsonString(const std::string& text,const char* key){
    const std::string needle=std::string("\"")+key+"\"";
    auto p=text.find(needle);if(p==std::string::npos)return {};
    p=text.find('"',text.find(':',p+needle.size()));if(p==std::string::npos)return {};
    return text.substr(p+1,text.find('"',p+1)-p-1);
}
void dump(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& ring,ID3D12Resource* texture,
          D3D12_RESOURCE_STATES initial,const std::filesystem::path& path,const Crop& crop){
    require(texture&&!std::filesystem::exists(path),"readback target");
    auto d=texture->GetDesc();const unsigned bpp=d.Format==DXGI_FORMAT_R8G8B8A8_UNORM?4:8;
    require(d.Format==DXGI_FORMAT_R8G8B8A8_UNORM||d.Format==DXGI_FORMAT_R16G16B16A16_FLOAT,"readback format");
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 bytes=0;
    ctx.device()->GetCopyableFootprints(&d,0,1,0,&fp,nullptr,nullptr,&bytes);
    D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd{};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=bytes;
    bd.Height=bd.DepthOrArraySize=bd.MipLevels=bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> buffer;
    require(SUCCEEDED(ctx.device()->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&buffer))),"readback allocation");
    Status status;unsigned slot;auto* list=ring.acquireNext(slot,status);require(list,"readback list");
    StateTracker states;states.set(texture,initial);states.transition(list,texture,D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION src{},dst{};src.pResource=texture;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource=buffer.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=fp;
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);states.transition(list,texture,initial);
    require(ring.submitAndSignal(slot)&&ring.waitIdle(),"readback completion");
    void* data=nullptr;D3D12_RANGE range{0,SIZE_T(bytes)};
    require(SUCCEEDED(buffer->Map(0,&range,&data)),"readback map");
    std::ofstream output(path,std::ios::binary);
    for(unsigned y=0;y<crop.h;++y)
        output.write(static_cast<const char*>(data)+fp.Offset+size_t(y+crop.y)*fp.Footprint.RowPitch+size_t(crop.x)*bpp,size_t(crop.w)*bpp);
    D3D12_RANGE empty{};buffer->Unmap(0,&empty);require(bool(output),"readback write");
    std::ofstream metadata(path.wstring()+L".json");
    metadata<<"{\"width\":"<<crop.w<<",\"height\":"<<crop.h<<",\"channels\":4,\"bytesPerPixel\":"<<bpp
            <<",\"x\":"<<crop.x<<",\"y\":"<<crop.y<<",\"textureWidth\":"<<d.Width<<",\"textureHeight\":"<<d.Height<<"}\n";
    require(bool(metadata),"readback metadata");
}
}
int wmain(int argc,wchar_t** argv){try{
    require(argc>=15,"usage: hdr_probe runtime input.rgba output width height frames contrast saturation middleGray peakNits cropX cropY cropW cropH [AMDshader.dxil] [--capture-contract] [--dump-every=N]");
    bool captureContract=false;unsigned dumpEvery=1;std::filesystem::path candidateShader;
    for(int i=15;i<argc;++i){
        const std::wstring option=argv[i];
        if(option==L"--capture-contract")captureContract=true;
        else if(option.starts_with(L"--dump-every="))dumpEvery=std::stoul(option.substr(13));
        else {require(candidateShader.empty()&&!option.starts_with(L"--"),"unknown or duplicate shader argument");candidateShader=option;}
    }
    require(dumpEvery>0,"invalid readback cadence");
    const auto runtime=std::filesystem::absolute(argv[1]),input=std::filesystem::path(argv[2]),out=std::filesystem::path(argv[3]);
    const unsigned w=std::stoul(argv[4]),h=std::stoul(argv[5]),frames=std::stoul(argv[6]);
    engine::VideoHdrSettings settings{true,std::stoul(argv[7]),std::stoul(argv[8]),std::stoul(argv[9]),std::stoul(argv[10])};
    Crop crop{std::stoul(argv[11]),std::stoul(argv[12]),std::stoul(argv[13]),std::stoul(argv[14])};
    require(w&&h&&frames&&settings.valid()&&crop.w&&crop.h&&crop.x<w&&crop.y<h&&crop.w<=w-crop.x&&crop.h<=h-crop.y,"invalid settings");
    require(std::filesystem::file_size(input)==uint64_t(w)*h*4*frames&&!std::filesystem::exists(out),"input length or output exists");
    std::filesystem::create_directories(out);
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    gfx::DeviceContextDesc dd;
    require(ctx.initialize(dd,status)&&ctx.adapter().vendorId==0x10de&&ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status),"NVIDIA device required for actual TrueHDR reference");
    EnhanceGraphDesc gd;gd.sourceWidth=gd.workWidth=w;gd.sourceHeight=gd.workHeight=h;gd.rgbInput=true;
    gd.enableNr=gd.enableSr=gd.enableFg=gd.enableNvofStandalone=false;gd.outputDitherStep=0;
    EnhanceGraph graph(ctx,ring);require(graph.initialize(gd)&&graph.createViews(),"SDR ingest graph");
    auto* linear=graph.diagnosticLinearInput();require(linear,"linear source");
    auto coded=makeTexture(ctx.device(),w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    auto nvidia=makeTexture(ctx.device(),w,h,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    auto amd=makeTexture(ctx.device(),w,h,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    require(coded&&nvidia&&amd,"HDR textures");
    ComputePass encode,expand;std::vector<uint8_t> code;
    require(encode.loadShader("ScaleBlit.dxil",code)&&encode.create(ctx.device(),code,2,1,1),"production sRGB encode");
    if(!candidateShader.empty()){std::ifstream shader(candidateShader,std::ios::binary);code.assign(std::istreambuf_iterator<char>(shader),{});}
    else require(expand.loadShader("VideoHdrExpand.dxil",code),"production AMD HDR shader");
    require(!code.empty()&&expand.create(ctx.device(),code,2,1,1),"AMD HDR pass");
    for(auto* pass:{&encode,&expand}){
        auto cpu=pass->heap->GetCPUDescriptorHandleForHeapStart();makeSrv(ctx.device(),linear,DXGI_FORMAT_R16G16B16A16_FLOAT,cpu);
        cpu.ptr+=pass->increment;makeUav(ctx.device(),pass==&encode?coded.Get():amd.Get(),pass==&encode?DXGI_FORMAT_R8G8B8A8_UNORM:DXGI_FORMAT_R16G16B16A16_FLOAT,cpu);
    }
    std::ifstream ids(runtime/L"../config/ngx-local.json",std::ios::binary);
    const std::string idText((std::istreambuf_iterator<char>(ids)),{});
    const auto project=jsonString(idText,"ngxProjectId"),version=jsonString(idText,"engineVersion");
    require(!project.empty()&&!version.empty(),"private NGX project identity");
    ngx::NgxCoreHost core;require(core.initialize(ctx.device(),runtime.wstring(),project.c_str(),version.c_str(),status),"NGX core");
    ngx::TrueHdrBackend backend;unsigned slot;auto* list=ring.acquireNext(slot,status);require(list,"feature list");
    require(backend.create(core,list,runtime.wstring())&&ring.submitAndSignal(slot)&&ring.waitIdle(),"actual NVIDIA TrueHDR creation");
    const auto freeFrame=[](AVFrame* p){av_frame_free(&p);};
    std::unique_ptr<AVFrame,decltype(freeFrame)> frame(av_frame_alloc(),freeFrame);require(bool(frame),"frame allocation");
    frame->format=AV_PIX_FMT_RGBA;frame->width=int(w);frame->height=int(h);
    frame->color_range=AVCOL_RANGE_JPEG;frame->color_trc=AVCOL_TRC_BT709;frame->color_primaries=AVCOL_PRI_BT709;
    // The fixture is decoded RGB. This optional interpretation reproduces the
    // live capture's SDR code preservation without pretending to recreate its
    // original YUV chroma samples or capture hardware.
    ColorDescription captureColor;captureColor.range=ColorRange::Full;
    captureColor.matrix=YuvMatrix::BT709;captureColor.transfer=TransferFunction::SRGB;
    captureColor.primaries=ColorPrimaries::BT709;captureColor.preserveSdrCodeValues=true;
    require(av_frame_get_buffer(frame.get(),32)>=0,"frame buffer");
    std::ifstream stream(input,std::ios::binary);StateTracker states;
    for(unsigned f=0;f<frames;++f){
        for(unsigned y=0;y<h;++y)stream.read(reinterpret_cast<char*>(frame->data[0]+size_t(y)*frame->linesize[0]),size_t(w)*4);
        require(bool(stream),"source frame read");EnhanceGraph::FrameOutputs result;
        require(graph.process(frame.get(),f*33.333,f==0,result,f+1,captureContract?&captureColor:nullptr)&&ring.waitIdle(),"source ingest");
        const auto linearState=graph.diagnosticResourceState(linear);states.set(linear,linearState);
        list=ring.acquireNext(slot,status);require(list,"HDR evaluation list");
        states.transition(list,linear,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        states.transition(list,coded.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float encodeConstants[8]={std::bit_cast<float>(w),std::bit_cast<float>(h),std::bit_cast<float>(w),std::bit_cast<float>(h),1,0,0,0};
        encode.bind(list,encodeConstants,encode.heap->GetGPUDescriptorHandleForHeapStart().ptr,encode.heap->GetGPUDescriptorHandleForHeapStart().ptr+encode.increment);
        list->Dispatch((w+15)/16,(h+15)/16,1);states.uavBarrier(list,coded.Get());
        states.transition(list,coded.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        states.transition(list,nvidia.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        require(backend.evaluate(list,coded.Get(),nvidia.Get(),settings),"actual NVIDIA TrueHDR evaluation");
        states.uavBarrier(list,nvidia.Get());
        states.transition(list,amd.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float hdrConstants[8]={std::bit_cast<float>(w),std::bit_cast<float>(h),float(settings.contrast),float(settings.saturation),float(settings.middleGray),float(settings.peakNits),0,0};
        expand.bind(list,hdrConstants,expand.heap->GetGPUDescriptorHandleForHeapStart().ptr,expand.heap->GetGPUDescriptorHandleForHeapStart().ptr+expand.increment);
        list->Dispatch((w+15)/16,(h+15)/16,1);states.uavBarrier(list,amd.Get());
        states.transition(list,linear,linearState);
        require(ring.submitAndSignal(slot)&&ring.waitIdle(),"HDR evaluation completion");
        const auto name="frame"+std::to_string(f);
        if(f%dumpEvery==0){
            dump(ctx,ring,linear,linearState,out/(name+"-linear.rgba16f"),crop);
            dump(ctx,ring,coded.Get(),states.get(coded.Get()),out/(name+"-srgb.rgba8"),crop);
            dump(ctx,ring,nvidia.Get(),states.get(nvidia.Get()),out/(name+"-nvidia.rgba16f"),crop);
            dump(ctx,ring,amd.Get(),states.get(amd.Get()),out/(name+"-amd.rgba16f"),crop);
        }
        std::cout<<"HDR_MATCHED frame="<<f<<" actualNvidia=1 productionAmdShader="<<candidateShader.empty()
                 <<" captureContract="<<captureContract<<" dumpEvery="<<dumpEvery<<" nr=0 fg=0 contrast="<<settings.contrast
                 <<" saturation="<<settings.saturation<<" gray="<<settings.middleGray<<" peak="<<settings.peakNits<<std::endl;
    }
    require(ring.waitIdle()&&backend.release(),"HDR release");core.shutdown();graph.shutdown();
    std::cout<<"HDR_MATCHED_OK frames="<<frames<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"HDR_MATCHED_FAILED "<<e.what()<<std::endl;return 1;}}
