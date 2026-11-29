// Actual D3D12 descriptor-copy regression, with exact GPU readback on WARP.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <string>
#include "rsx_d3d12_srv_batch.h"
#include "rsx_d3d12_null_srv.h"
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"d3dcompiler.lib")
using Microsoft::WRL::ComPtr;
#define OK(x) do { HRESULT hr=(x);if(FAILED(hr)){fprintf(stderr,"HRESULT %08lX line %d\n",hr,__LINE__);return 1;} } while(0)
int main() {
 ComPtr<IDXGIFactory4> factory;OK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
 ComPtr<IDXGIAdapter> adapter;OK(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
 ComPtr<ID3D12Device> dev;OK(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
 D3D12_COMMAND_QUEUE_DESC qd={};ComPtr<ID3D12CommandQueue> queue;OK(dev->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue)));
 ComPtr<ID3D12CommandAllocator> alloc;OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
 ComPtr<ID3D12GraphicsCommandList> cl;OK(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&cl)));OK(cl->Close());
 D3D12_DESCRIPTOR_RANGE range={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,16,0,0,0};
 D3D12_ROOT_PARAMETER rp[2]={};rp[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;rp[0].DescriptorTable={1,&range};rp[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
 D3D12_ROOT_SIGNATURE_DESC rd={};rd.NumParameters=2;rd.pParameters=rp;
 ComPtr<ID3DBlob> blob,err;OK(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&err));
 ComPtr<ID3D12RootSignature> root;OK(dev->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)));
 std::string hlsl="Texture2D<float4> tex[16]:register(t0);RWStructuredBuffer<float4> output:register(u0);[numthreads(1,1,1)]void main(){";
 for(unsigned i=0;i<16;i++)hlsl+="output["+std::to_string(i)+"]=tex["+std::to_string(i)+"].Load(int3(0,0,0));";
 hlsl+="}";ComPtr<ID3DBlob> cs;OK(D3DCompile(hlsl.data(),hlsl.size(),"srv-copy-test",nullptr,nullptr,"main","cs_5_0",0,0,&cs,&err));
 D3D12_COMPUTE_PIPELINE_STATE_DESC pd={};pd.pRootSignature=root.Get();pd.CS={cs->GetBufferPointer(),cs->GetBufferSize()};ComPtr<ID3D12PipelineState> pso;OK(dev->CreateComputePipelineState(&pd,IID_PPV_ARGS(&pso)));
 D3D12_DESCRIPTOR_HEAP_DESC hd={};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.NumDescriptors=RSX_SRV_BATCH_SOURCES;
 ComPtr<ID3D12DescriptorHeap> sources;OK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&sources)));hd.NumDescriptors=48;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
 ComPtr<ID3D12DescriptorHeap> visible;OK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&visible)));UINT inc=dev->GetDescriptorHandleIncrementSize(hd.Type);
 D3D12_RESOURCE_DESC bd={};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=8192;bd.Height=1;bd.DepthOrArraySize=1;bd.MipLevels=1;bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
 D3D12_HEAP_PROPERTIES hp={};hp.Type=D3D12_HEAP_TYPE_UPLOAD;ComPtr<ID3D12Resource> upload;OK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)));
 hp.Type=D3D12_HEAP_TYPE_READBACK;ComPtr<ID3D12Resource> read;OK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
 hp.Type=D3D12_HEAP_TYPE_DEFAULT;bd.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;ComPtr<ID3D12Resource> output;OK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&output)));
 ComPtr<ID3D12Fence> fence;OK(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));HANDLE event=CreateEvent(nullptr,FALSE,FALSE,nullptr);if(!event)return 1;UINT64 serial=0;
 auto submit=[&]()->HRESULT {HRESULT hr=cl->Close();if(FAILED(hr))return hr;ID3D12CommandList* lists[]={cl.Get()};queue->ExecuteCommandLists(1,lists);hr=queue->Signal(fence.Get(),++serial);if(FAILED(hr))return hr;hr=fence->SetEventOnCompletion(serial,event);if(FAILED(hr))return hr;return WaitForSingleObject(event,10000)==WAIT_OBJECT_0?S_OK:E_FAIL;};
 rsx_srv_batch_cache cache={};rsx_d3d12_null_srv nulls[16]={};unsigned skipped=0;
 rsx_srv_batch_view collision[2]={{0x1000,2,D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,0},{0x1010,2,D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,0}};
 while(rsx_srv_batch_bucket(collision[0])!=rsx_srv_batch_bucket(collision[1]))collision[1].resource+=16;
 for(unsigned frame=0;frame<8;frame++) {
  // Fresh GPU resources and different pixels, but deliberately reused identity keys.
  ComPtr<ID3D12Resource> textures[8];float colors[8][4];float* mapped=nullptr;OK(upload->Map(0,nullptr,(void**)&mapped));
  for(unsigned i=0;i<8;i++){for(unsigned k=0;k<4;k++)colors[i][k]=(float)(1+frame*100+i*10+k);memcpy(mapped+i*128,colors[i],16);}upload->Unmap(0,nullptr);
  D3D12_RESOURCE_DESC td={};td.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;td.Width=td.Height=1;td.DepthOrArraySize=td.MipLevels=1;td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.SampleDesc.Count=1;
  OK(alloc->Reset());OK(cl->Reset(alloc.Get(),nullptr));
  for(unsigned i=0;i<8;i++) {
   OK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&td,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&textures[i])));
   D3D12_TEXTURE_COPY_LOCATION src={};src.pResource=upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint.Offset=i*512;src.PlacedFootprint.Footprint={td.Format,1,1,1,256};
   D3D12_TEXTURE_COPY_LOCATION dst={};dst.pResource=textures[i].Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;cl->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
   D3D12_RESOURCE_BARRIER b={};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={textures[i].Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};cl->ResourceBarrier(1,&b);
  }
  OK(submit());if(frame==4)cache.generation=UINT32_MAX;rsx_srv_batch_begin(&cache);
  for(unsigned draw=0;draw<8;draw++)for(unsigned batch=0;batch<3;batch++) {
   D3D12_CPU_DESCRIPTOR_HANDLE handles[16],destinations[16];float expected[16][4]={};UINT copies=0;
   for(unsigned unit=0;unit<16;unit++) {
    unsigned index=(draw+unit)%8;if(unit<2)index=unit;bool nullview=unit==15 || (unit==14 && draw%3==0);
    UINT mapping=(unit==2 && (draw&1))?D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(2,1,0,3):D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    rsx_srv_batch_view key={(uintptr_t)(0x100000+index*16),2,mapping,0};if(unit<2)key=collision[unit];if(nullview)key.resource=0;
    if(!nullview)for(unsigned k=0;k<4;k++)expected[unit][k]=colors[index][(mapping>>(3*k))&7];
    if(batch==2 && rsx_d3d12_null_srv_reuse(&nulls[unit],!nullview,2,mapping,0)){skipped++;continue;}
    D3D12_CPU_DESCRIPTOR_HANDLE destination=visible->GetCPUDescriptorHandleForHeapStart();destination.ptr+=(SIZE_T)(batch*16+unit)*inc;
    D3D12_CPU_DESCRIPTOR_HANDLE dst=destination;int create=1;
    if(batch){unsigned slot=rsx_srv_batch_select(&cache,key,unit,draw,unit!=3,&create);dst=sources->GetCPUDescriptorHandleForHeapStart();dst.ptr+=(SIZE_T)slot*inc;}
    if(create){D3D12_SHADER_RESOURCE_VIEW_DESC sv={};sv.Format=td.Format;sv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;sv.Shader4ComponentMapping=mapping;sv.Texture2D.MipLevels=1;dev->CreateShaderResourceView(nullview?nullptr:textures[index].Get(),&sv,dst);}handles[copies]=dst;destinations[copies++]=destination;
   }
   if(batch==1)dev->CopyDescriptors(1,destinations,&copies,copies,handles,nullptr,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
   if(batch==2 && copies)dev->CopyDescriptors(copies,destinations,nullptr,copies,handles,nullptr,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
   OK(alloc->Reset());OK(cl->Reset(alloc.Get(),pso.Get()));ID3D12DescriptorHeap* heaps[]={visible.Get()};cl->SetDescriptorHeaps(1,heaps);cl->SetComputeRootSignature(root.Get());auto gpu=visible->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=(UINT64)batch*16*inc;cl->SetComputeRootDescriptorTable(0,gpu);cl->SetComputeRootUnorderedAccessView(1,output->GetGPUVirtualAddress());cl->Dispatch(1,1,1);
   D3D12_RESOURCE_BARRIER b={};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={output.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};cl->ResourceBarrier(1,&b);cl->CopyBufferRegion(read.Get(),0,output.Get(),0,sizeof expected);b.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE;b.Transition.StateAfter=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;cl->ResourceBarrier(1,&b);OK(submit());
   void* data=nullptr;D3D12_RANGE r={0,sizeof expected};OK(read->Map(0,&r,&data));bool equal=memcmp(data,expected,sizeof expected)==0;D3D12_RANGE empty={};read->Unmap(0,&empty);
   if(!equal){fprintf(stderr,"FAIL GPU view contents frame=%u draw=%u batch=%u\n",frame,draw,batch);return 1;}
  }
 }
 CloseHandle(event);if(!skipped){puts("FAIL no destination null reuse");return 1;}printf("PASS 192 D3D12 WARP descriptor tables: direct/full/sparse exact GPU contents, %u null reuses, real-to-null transitions, swizzles, collisions, transient views, resource generations and wrap\n",skipped);return 0;
}
