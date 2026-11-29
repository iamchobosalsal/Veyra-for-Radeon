// SPDX-License-Identifier: GPL-3.0-only
// Real-shader contracts for the native SDR -> HDR curve, on any D3D12 adapter.
#include "veyra/pipeline/GpuPassUtils.h"
#include <dxgi1_6.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace veyra::pipeline;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void hr(HRESULT result,const char* message){require(SUCCEEDED(result),message);}
struct Host {
 ComPtr<ID3D12Device> device; ComPtr<ID3D12CommandQueue> queue; ComPtr<ID3D12CommandAllocator> allocator;
 ComPtr<ID3D12GraphicsCommandList> list; ComPtr<ID3D12Fence> fence; HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr); UINT64 serial=0;
 Host(){
  ComPtr<IDXGIFactory6> factory;hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"factory");
  for(UINT i=0;!device;++i){ComPtr<IDXGIAdapter1> adapter;if(FAILED(factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter))))break;
   DXGI_ADAPTER_DESC1 desc{};adapter->GetDesc1(&desc);if(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)continue;
   if(SUCCEEDED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device))))std::wcout<<L"ADAPTER "<<desc.Description<<std::endl;
  }
  require(bool(device),"D3D12 hardware required");D3D12_COMMAND_QUEUE_DESC q{};hr(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");
  hr(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)),"allocator");hr(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"list");hr(list->Close(),"close");
  hr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");require(event!=nullptr,"event");
 }
 ~Host(){CloseHandle(event);}
 void begin(){hr(allocator->Reset(),"allocator reset");hr(list->Reset(allocator.Get(),nullptr),"list reset");}
 void complete(){hr(list->Close(),"close");ID3D12CommandList* batch[]{list.Get()};queue->ExecuteCommandLists(1,batch);hr(queue->Signal(fence.Get(),++serial),"signal");hr(fence->SetEventOnCompletion(serial,event),"completion");require(WaitForSingleObject(event,20000)==WAIT_OBJECT_0,"timeout");hr(device->GetDeviceRemovedReason(),"device removed");}
};
struct Transfer {
 ComPtr<ID3D12Resource> resource;D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};unsigned width,height;
 Transfer(Host& host,ID3D12Resource* texture,bool upload){const auto desc=texture->GetDesc();width=unsigned(desc.Width);height=desc.Height;UINT64 bytes=0;host.device->GetCopyableFootprints(&desc,0,1,0,&footprint,nullptr,nullptr,&bytes);
  if(upload)resource=makeUploadBuffer(host.device.Get(),bytes);else{D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_READBACK;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=bytes;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;hr(host.device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&resource)),"readback");}require(bool(resource),"transfer");
 }
 void write(const std::vector<float>& pixels){uint8_t* data=nullptr;hr(resource->Map(0,nullptr,reinterpret_cast<void**>(&data)),"upload map");for(unsigned y=0;y<height;++y)memcpy(data+footprint.Offset+y*footprint.Footprint.RowPitch,pixels.data()+size_t(y)*width*4,width*16);resource->Unmap(0,nullptr);}
 std::vector<float> read(){uint8_t* data=nullptr;hr(resource->Map(0,nullptr,reinterpret_cast<void**>(&data)),"read map");std::vector<float> pixels(size_t(width)*height*4);for(unsigned y=0;y<height;++y)memcpy(pixels.data()+size_t(y)*width*4,data+footprint.Offset+y*footprint.Footprint.RowPitch,width*16);resource->Unmap(0,nullptr);return pixels;}
 void copy(ID3D12GraphicsCommandList* list,ID3D12Resource* texture,bool upload){D3D12_TEXTURE_COPY_LOCATION buffer{},tex{};buffer.pResource=resource.Get();buffer.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;buffer.PlacedFootprint=footprint;tex.pResource=texture;tex.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;list->CopyTextureRegion(upload?&tex:&buffer,0,0,0,upload?&buffer:&tex,nullptr);}
};
float luma(const float* p){return .2126f*p[0]+.7152f*p[1]+.0722f*p[2];}
}
int main(int argc,char** argv){try{
 require(argc==2,"usage: VideoHdrCurveGpuTests candidate.dxil");
 Host host;StateTracker states;constexpr unsigned width=513,height=19;
 auto input=makeTexture(host.device.Get(),width,height,DXGI_FORMAT_R32G32B32A32_FLOAT,false);
 auto output=makeTexture(host.device.Get(),width,height,DXGI_FORMAT_R32G32B32A32_FLOAT,true);
 require(input&&output,"textures");Transfer upload(host,input.Get(),true),readback(host,output.Get(),false);
 std::ifstream file(argv[1],std::ios::binary);std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)),{});
 ComputePass pass;require(pass.create(host.device.Get(),code,2,1,1),"shader pass");
 auto cpu=pass.heap->GetCPUDescriptorHandleForHeapStart();makeSrv(host.device.Get(),input.Get(),DXGI_FORMAT_R32G32B32A32_FLOAT,cpu);
 cpu.ptr+=pass.increment;makeUav(host.device.Get(),output.Get(),DXGI_FORMAT_R32G32B32A32_FLOAT,cpu);
 auto image=[&](auto sample){std::vector<float> pixels(size_t(width)*height*4);
  for(unsigned y=0;y<height;++y)for(unsigned x=0;x<width;++x){const auto rgb=sample(x,y);auto* p=pixels.data()+(y*width+x)*4;std::copy(rgb.begin(),rgb.end(),p);p[3]=.375f;}return pixels;};
 auto uniform=[&](float v){return image([&](unsigned,unsigned){return std::array{v,v,v};});};
 auto run=[&](const std::vector<float>& pixels,float contrast=125,float saturation=75,float gray=44,float peak=1000){
  upload.write(pixels);host.begin();states.transition(host.list.Get(),input.Get(),D3D12_RESOURCE_STATE_COPY_DEST);upload.copy(host.list.Get(),input.Get(),true);
  states.transition(host.list.Get(),input.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);states.transition(host.list.Get(),output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  const float constants[]={std::bit_cast<float>(width),std::bit_cast<float>(height),contrast,saturation,gray,peak,0,0};
  auto gpu=pass.heap->GetGPUDescriptorHandleForHeapStart();pass.bind(host.list.Get(),constants,gpu.ptr,gpu.ptr+pass.increment);
  host.list->Dispatch((width+15)/16,(height+15)/16,1);states.uavBarrier(host.list.Get(),output.Get());states.transition(host.list.Get(),output.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
  readback.copy(host.list.Get(),output.Get(),false);host.complete();auto out=readback.read();
  for(size_t i=0;i<out.size();++i){require(std::isfinite(out[i]),"nonfinite result");if(i%4==3)require(out[i]==.375f,"alpha changed");else require(out[i]>=0&&out[i]*80<=peak+.005f,"out of output gamut");}
  return out;
 };
 constexpr float pivot=.21404114048223255f;
 auto ramp=image([](unsigned x,unsigned){float v=x<16?0.f:x<32?pivot:x<48?0.f:x<497?float(x-48)/448.f:1.f;return std::array{v,v,v};});
 unsigned sweeps=0;
 for(float contrast:{0.f,25.f,50.f,75.f,100.f,125.f,150.f,175.f,200.f})
  for(float gray:{10.f,44.f,100.f})for(float peak:{400.f,1000.f,2000.f}){
   auto out=run(ramp,contrast,75,gray,peak);auto nits=[&](unsigned x){return out[(9*width+x)*4]*80;};
   require(nits(8)==0,"black lifted");require(std::abs(nits(24)-gray)<.005f,"encoded 50% gray anchor depends on peak/contrast");
   if(std::abs(nits(505)-peak)>=.01f)std::cout<<"WHITE contrast="<<contrast<<" gray="<<gray<<" peak="<<peak<<" actual="<<nits(505)<<std::endl;
   require(std::abs(nits(505)-peak)<.05f,"SDR white does not reach selected peak");
   for(unsigned x=49;x<497;++x)require(nits(x)+.002f>=nits(x-1),"neutral ramp reverses");++sweeps;
  }
 std::cout<<"PASS black/gray/white anchors, finite gamut, monotone ramp over "<<sweeps<<" control combinations and partial thread groups\n";
 // Equal-luminance chromatic and neutral patches must receive the same tone
 // mapping. Neutral saturation is identity for hue; saturation0 is achromatic.
 const std::array colors{std::array{1.f,0.f,0.f},std::array{0.f,1.f,0.f},std::array{0.f,0.f,1.f},std::array{.7f,.35f,.2f},std::array{.3f,.15f,.1f},std::array{.4f,.3f,.2f}};
 for(const auto& rgb:colors){const float y=luma(rgb.data());auto colored=image([&](unsigned,unsigned){return rgb;});
  for(float contrast:{0.f,100.f,125.f,200.f}){
   auto gray=run(uniform(y),contrast);float expected=luma(gray.data())*80;
   float previousChroma=-1;
   for(float saturation:{0.f,75.f,150.f,200.f}){auto out=run(colored,contrast,saturation);const float actual=luma(out.data())*80;
    require(std::abs(actual-expected)<.005f,"saturation/hue changed mapped luminance");
    const float chroma=std::max({out[0],out[1],out[2]})-std::min({out[0],out[1],out[2]});
    require(chroma+1e-5f>=previousChroma,"saturation control reverses");previousChroma=chroma;
    if(saturation==0)require(std::abs(out[0]-out[1])+std::abs(out[1]-out[2])<1e-6f,"zero saturation retained chroma");
    if(saturation==75){for(unsigned c=0;c<3;++c)require(std::abs(out[c]-rgb[c]*(actual/(80*y)))<2e-5f,"neutral saturation changed hue");}
   }
  }
 }
 std::cout<<"PASS equal-luminance red/green/blue/skin mapping; saturation preserves luminance and hue with bounded gamut\n";
 // Actual TrueHDR neutral and chromatic chart readings, not the implementation
 // formula. Loose tolerances account for the reference's 8-bit sRGB ingress.
 struct Reference{std::array<float,3> input;float contrast,expected,tolerance;};
 for(const auto& r:std::array{
  Reference{{.1790771484f,.1790771484f,.1790771484f},125,36.3672f,1.5f},
  Reference{{.5004882813f,.5004882813f,.5004882813f},125,138.594f,5.f},
  Reference{{.7983398438f,.7983398438f,.7983398438f},125,373.438f,12.f},
  Reference{{.5004882813f,.5004882813f,.5004882813f},100,132.031f,5.f},
  Reference{{1.f,0.f,0.f},125,43.688f,2.f},
  Reference{{0.f,0.f,1.f},125,14.186f,2.f},
  Reference{{.3f,.15f,.1f},125,36.421f,2.f}}){
   auto out=run(image([&](unsigned,unsigned){return r.input;}),r.contrast);const float actual=luma(out.data())*80;
   require(std::abs(actual-r.expected)<r.tolerance,"large measured HDR curve mismatch");std::cout<<"MEASURED contrast="<<r.contrast<<" candidate="<<actual<<" reference="<<r.expected<<'\n';
 }
 // No history or scene-dependent exposure: identical frames repeat exactly.
 auto structured=image([](unsigned x,unsigned y){float v=.02f+.96f*float((x*13+y*19)%509)/508.f;return std::array{v,v*.8f,v*.6f};});
 require(run(structured)==run(structured),"static scene is not repeatable");
 auto a=run(structured,125,75,88,1000),b=run(structured,125,75,44,500);
 for(size_t i=0;i<a.size();++i)if(i%4!=3)require(std::abs(a[i]-2*b[i])<5e-5f,"gray/peak scale covariance broken");
 std::cout<<"PASS static repeat and middle-gray/peak scale covariance\n";
 // Eligible neighboring values must not cause a step when the guide engages.
 // Test both blend endpoints and its midpoint with unequal surrounding light.
 for(float boundary:{.45f,.5f,.55f})for(float neighborOffset:{-.018f,.018f}){
  auto below=image([&](unsigned x,unsigned y){float v=x==256&&y==9?boundary-1e-5f:boundary+neighborOffset;return std::array{v,v,v};});
  auto above=image([&](unsigned x,unsigned y){float v=x==256&&y==9?boundary+1e-5f:boundary+neighborOffset;return std::array{v,v,v};});
  auto a=run(below),b=run(above);const size_t center=(9*width+256)*4;
  require(std::abs(b[center]-a[center])*80<.03f,"highlight guide has a threshold discontinuity");
 }
 std::cout<<"PASS continuous highlight-guide onset\n";
 // Each independent 3x3 tile varies only its center against fixed neighbors.
 // A neutral ramp alone cannot detect local reversal caused by guide weights.
 constexpr unsigned columns=width/3,rows=height/3,centers=columns*rows;
 for(const auto& controls:std::array{std::array{200.f,100.f,400.f},std::array{0.f,100.f,400.f},std::array{0.f,10.f,2000.f},std::array{200.f,10.f,2000.f},std::array{100.f,44.f,1000.f},std::array{125.f,44.f,1000.f},std::array{150.f,64.f,800.f}})
  for(float neighbor:{.02f,.45f,.7f,1.f}){
   auto tiles=image([&](unsigned x,unsigned y){float v=neighbor;if(x%3==1&&y%3==1&&x/3<columns&&y/3<rows)v=float((y/3)*columns+x/3)/(centers-1);return std::array{v,v,v};});
   auto out=run(tiles,controls[0],75,controls[1],controls[2]);float previous=-1;
   for(unsigned i=0;i<centers;++i){const float value=out[((i/columns*3+1)*width+(i%columns*3+1))*4]*80;
    require(value+.003f>=previous,"fixed-neighbor pixel response reverses");previous=value;}
  }
 std::cout<<"PASS fixed-neighbor pixel response at default and extreme controls\n";
 const auto black=run(uniform(0));
 for(float invalid:{std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){
  auto bad=image([&](unsigned,unsigned){return std::array{invalid,.3f,.2f};});require(run(bad)==black,"nonfinite RGB was not contained");
 }
 require(run(image([](unsigned,unsigned){return std::array{2.f,-.2f,.3f};}))==run(image([](unsigned,unsigned){return std::array{1.f,0.f,.3f};})),"SDR clipping contract changed");
 std::cout<<"PASS invalid-input containment and SDR clipping\n";
 // A sharp edge or one-pixel diagonal must not inherit light from the other
 // side. Uniform samples provide an independent edge-response reference.
 const auto dark=run(uniform(.02f)),bright=run(uniform(.9f));
 auto edge=run(image([](unsigned x,unsigned y){float v=x==2*y||x==2*y+1||x>310?.02f:.9f;return std::array{v,v,v};}));
 for(unsigned y=0;y<height;++y)for(unsigned x=0;x<width;++x){bool d=x==2*y||x==2*y+1||x>310;require(std::abs(edge[(y*width+x)*4]-(d?dark[0]:bright[0]))<2e-5f,"edge halo or thin-line loss");}
 // Spatially incoherent highlight fluctuation must be amplified less than a
 // coherent lighting change of the same magnitude, while retaining mean light.
 for(float base:{.75f,.85f,.95f}){
  auto lo=run(uniform(base-.005f)),hi=run(uniform(base+.005f));
  auto p=run(image([&](unsigned x,unsigned y){float v=base+((x+y)%2?.005f:-.005f);return std::array{v,v,v};}));
  auto q=run(image([&](unsigned x,unsigned y){float v=base+((x+y)%2?-.005f:.005f);return std::array{v,v,v};}));
  double change=0,mean=0;unsigned count=0;
  for(unsigned y=2;y<height-2;++y)for(unsigned x=2;x<width-2;++x){auto i=(y*width+x)*4;change+=std::abs(p[i]-q[i]);mean+=(p[i]+q[i])*.5;++count;}
  change/=count;mean/=count;const double coherent=hi[0]-lo[0],referenceMean=(hi[0]+lo[0])*.5;
  require(change<coherent*.9,"highlight gain does not attenuate incoherent noise");require(std::abs(mean-referenceMean)<referenceMean*.01,"highlight guide changed average light");
  std::cout<<"GUIDE base="<<base<<" incoherent/coherent="<<change/coherent<<'\n';
 }
 std::cout<<"HDR_CURVE_PASS\n";return 0;
}catch(const std::exception& error){std::cerr<<"HDR_CURVE_FAIL "<<error.what()<<std::endl;return 1;}}
