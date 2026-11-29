// SPDX-License-Identifier: GPL-3.0-only
// Replays recorded NN tensors through the production GPU postprocessing passes.
// This does NOT re-run inference or validate a changed preceding model layer.
#include "veyra/pipeline/NrTemporalPass.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <bit>
#include <cstring>

using namespace veyra;
using namespace veyra::pipeline;
namespace {
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
std::vector<uint8_t> read(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary|std::ios::ate);require(bool(in),"missing recorded tensor");
    std::vector<uint8_t> data(static_cast<size_t>(in.tellg()));in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()),data.size());require(bool(in),"read tensor");return data;
}
void save(const std::filesystem::path& path,const std::vector<uint8_t>& data){
    std::ofstream out(path,std::ios::binary);out.write(reinterpret_cast<const char*>(data.data()),data.size());require(bool(out),"write tensor");
}
struct Transfer {
    ComPtr<ID3D12Resource> resource;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    unsigned width,height,bpp;
    Transfer(ID3D12Device* device,ID3D12Resource* texture,unsigned bytes,bool upload):bpp(bytes){
        const auto d=texture->GetDesc();width=unsigned(d.Width);height=d.Height;UINT64 size=0;
        device->GetCopyableFootprints(&d,0,1,0,&footprint,nullptr,nullptr,&size);
        if(upload)resource=makeUploadBuffer(device,size);
        else {
            D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC r{};r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;r.Width=size;r.Height=1;
            r.DepthOrArraySize=r.MipLevels=1;r.SampleDesc.Count=1;r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            require(SUCCEEDED(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&r,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&resource))),"readback allocation");
        }
        require(bool(resource),"transfer allocation");
    }
    void write(const std::vector<uint8_t>& data){
        require(data.size()==size_t(width)*height*bpp,"recorded tensor shape mismatch");
        uint8_t* p=nullptr;require(SUCCEEDED(resource->Map(0,nullptr,reinterpret_cast<void**>(&p))),"upload map");
        for(unsigned y=0;y<height;++y)memcpy(p+footprint.Offset+size_t(y)*footprint.Footprint.RowPitch,data.data()+size_t(y)*width*bpp,width*bpp);
        resource->Unmap(0,nullptr);
    }
    std::vector<uint8_t> read(){
        uint8_t* p=nullptr;require(SUCCEEDED(resource->Map(0,nullptr,reinterpret_cast<void**>(&p))),"readback map");
        std::vector<uint8_t> data(size_t(width)*height*bpp);
        for(unsigned y=0;y<height;++y)memcpy(data.data()+size_t(y)*width*bpp,p+footprint.Offset+size_t(y)*footprint.Footprint.RowPitch,width*bpp);
        D3D12_RANGE empty{0,0};resource->Unmap(0,&empty);return data;
    }
    void copy(ID3D12GraphicsCommandList* list,ID3D12Resource* texture,bool upload){
        D3D12_TEXTURE_COPY_LOCATION buf{},tex{};buf.pResource=resource.Get();buf.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;buf.PlacedFootprint=footprint;
        tex.pResource=texture;tex.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(upload?&tex:&buf,0,0,0,upload?&buf:&tex,nullptr);
    }
};
}

int main(int argc,char** argv){try {
    require(argc==9||argc==10,"usage: replay recordedDir outputDir layer frames refineMode temporal adaptive responseMs [cleanAnchor]; refineMode=0/raw,1/legacy,2/preserve");
    const std::filesystem::path dir=argv[1],out=argv[2];
    const unsigned layer=std::stoul(argv[3]),frames=std::stoul(argv[4]),refineMode=std::stoul(argv[5]);
    const bool temporal=std::stoi(argv[6])!=0,adaptive=std::stoi(argv[7])!=0;
    const float response=std::stof(argv[8]);
    const bool cleanAnchor=argc==10&&std::stoi(argv[9])!=0;
    require((layer==1||layer==2)&&frames>0&&refineMode<=2,"invalid replay options");
    // Fixed diagnostic crop documented in the matched 4K sequence metadata.
    constexpr unsigned width=1000,height=1200,nw=500,nh=600;
    std::filesystem::create_directories(out);
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status=Status::Ok;
    gfx::DeviceContextDesc desc;desc.enableDebugLayer=false;
    require(ctx.initialize(desc,status),"D3D12 context");
    require(ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),2,status),"command ring");
    const auto rgba=DXGI_FORMAT_R16G16B16A16_FLOAT;
    auto base=makeTexture(ctx.device(),width,height,rgba,true);
    auto input=makeTexture(ctx.device(),nw,nh,rgba,true);
    auto clean=makeTexture(ctx.device(),nw,nh,rgba,true);
    auto neural=makeTexture(ctx.device(),nw,nh,rgba,true);
    auto processed=makeTexture(ctx.device(),nw,nh,rgba,true);
    auto flow=makeTexture(ctx.device(),width,height,DXGI_FORMAT_R16G16_FLOAT,true);
    auto output=makeTexture(ctx.device(),width,height,rgba,true);
    require(base&&input&&clean&&neural&&processed&&flow&&output,"textures");
    NrTemporalPass history;
    if(temporal)require(history.initialize(ctx.device(),cleanAnchor?clean.Get():input.Get(),flow.Get(),processed.Get(),engine::NrAntiFlicker::Flow,response,true,adaptive),"temporal pass");
    ComputePass refine,composite;std::vector<uint8_t> shader;
    auto* refinementOutput=temporal?history.raw():processed.Get();
    if(refineMode){
        require(loadShaderBytes("NrStackRefine.dxil",shader)&&refine.create(ctx.device(),shader,3,2,1,8),"refine pass");
        DescriptorStager staging;require(staging.initialize(ctx.device(),2),"refine staging");
        staging.stageSrv(input.Get(),nullptr,refine.heap.Get(),0);staging.stageSrv(neural.Get(),nullptr,refine.heap.Get(),1);
        makeUav(ctx.device(),refinementOutput,rgba,cpuHandleOf(refine,2));
    }
    auto* finalNr=temporal||refineMode?processed.Get():neural.Get();
    require(loadShaderBytes("NrResidualComposite.dxil",shader)&&composite.create(ctx.device(),shader,4,3,1,40),"composite pass");
    DescriptorStager staging;require(staging.initialize(ctx.device(),3),"composite staging");
    staging.stageSrv(base.Get(),nullptr,composite.heap.Get(),0);staging.stageSrv(input.Get(),nullptr,composite.heap.Get(),1);staging.stageSrv(finalNr,nullptr,composite.heap.Get(),2);
    makeUav(ctx.device(),output.Get(),rgba,cpuHandleOf(composite,3));
    Transfer upBase(ctx.device(),base.Get(),8,true),upInput(ctx.device(),input.Get(),8,true),upNeural(ctx.device(),neural.Get(),8,true),upFlow(ctx.device(),flow.Get(),4,true);
    Transfer upClean(ctx.device(),clean.Get(),8,true);
    Transfer down(ctx.device(),output.Get(),8,false),downNr(ctx.device(),finalNr,8,false);
    StateTracker states;
    for(unsigned frame=0;frame<frames;++frame){
        const std::string prefix="frame"+std::to_string(frame);
        upBase.write(read(dir/(prefix+(layer==1?"-base.rgba16f":"-layer1.rgba16f"))));
        upInput.write(read(dir/(prefix+"-input"+std::to_string(layer)+".rgba16f")));
        upClean.write(read(dir/(prefix+"-input1.rgba16f")));
        upNeural.write(read(dir/(prefix+"-neural"+std::to_string(layer)+".rgba16f")));
        upFlow.write(read(dir/(prefix+"-flow.rg16f")));
        unsigned slot;auto* list=ring.acquireNext(slot,status);require(list!=nullptr,"command list");
        auto upload=[&](Transfer& t,ID3D12Resource* texture){states.transition(list,texture,D3D12_RESOURCE_STATE_COPY_DEST);t.copy(list,texture,true);states.transition(list,texture,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);};
        upload(upBase,base.Get());upload(upInput,input.Get());upload(upNeural,neural.Get());upload(upFlow,flow.Get());
        upload(upClean,clean.Get());
        if(refineMode){
            states.transition(list,refinementOutput,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            float c[8]{};c[0]=std::bit_cast<float>(unsigned(refineMode==2));
            refine.bind(list,c,gpuHandleOf(refine,0).ptr,gpuHandleOf(refine,2).ptr);list->Dispatch((nw+15)/16,(nh+15)/16,1);
            states.uavBarrier(list,refinementOutput);
        }else if(temporal){
            states.transition(list,neural.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);states.transition(list,history.raw(),D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(history.raw(),neural.Get());
        }
        if(temporal)history.run(list,states,frame==0,true,33.333,1.f,{}, {},false);
        states.transition(list,finalNr,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        states.transition(list,output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        float c[40]={1.f,1.f,1.f,1.f,1.f};
        composite.bind(list,c,gpuHandleOf(composite,0).ptr,gpuHandleOf(composite,3).ptr);list->Dispatch((width+15)/16,(height+15)/16,1);
        states.uavBarrier(list,output.Get());states.transition(list,output.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);down.copy(list,output.Get(),false);
        states.transition(list,finalNr,D3D12_RESOURCE_STATE_COPY_SOURCE);downNr.copy(list,finalNr,false);
        require(ring.submitAndSignal(slot)&&ring.waitIdle(),"GPU completion");
        save(out/(prefix+"-layer"+std::to_string(layer)+".rgba16f"),down.read());
        save(out/(prefix+"-processed.rgba16f"),downNr.read());
    }
    std::ofstream receipt(out/"replay.json");
    receipt<<"{\"recordedDir\":\""<<dir.generic_string()<<"\",\"layer\":"<<layer<<",\"frames\":"<<frames
           <<",\"refineMode\":"<<refineMode<<",\"temporal\":"<<temporal<<",\"adaptive\":"<<adaptive<<",\"responseMs\":"<<response
           <<",\"cleanAnchor\":"<<cleanAnchor<<",\"width\":1000,\"height\":1200,\"cropEdgeExclusion\":80,\"inferenceRerun\":false}";
    std::cout<<"completed recorded tensor replay frames="<<frames<<" layer="<<layer<<'\n';return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
