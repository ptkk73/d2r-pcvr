#pragma once
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "layer_slots.h"

namespace framevr {
// The slot fence protects the heap and command allocator. Each draw uses its
// own descriptor until the list completes, even for two crops of one texture.
class SlotBlit {
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> sources,target;
public:
    bool Initialize(ID3D12Device* device,DXGI_FORMAT format){
        using Microsoft::WRL::ComPtr;
        struct Library {HMODULE module;~Library(){if(module)FreeLibrary(module);}} compiler{LoadLibraryW(L"d3dcompiler_47.dll")};
        auto compile=compiler.module?reinterpret_cast<decltype(&D3DCompile)>(GetProcAddress(compiler.module,"D3DCompile")):nullptr;
        auto d12=GetModuleHandleW(L"d3d12.dll");
        auto serialize=d12?reinterpret_cast<decltype(&D3D12SerializeRootSignature)>(GetProcAddress(d12,"D3D12SerializeRootSignature")):nullptr;
        if(!compile||!serialize)return false;
        static constexpr char shader[]=R"(
Texture2D src : register(t0);
SamplerState linearClamp : register(s0);
cbuffer Rect : register(b0) { float4 crop; float2 texel; };
float4 VS(uint id:SV_VertexID,out float2 uv:TEXCOORD0):SV_Position {
    uv=float2((id<<1)&2,id&2);
    return float4(uv*float2(2,-2)+float2(-1,1),0,1);
}
float4 PS(float2 uv:TEXCOORD0):SV_Target {
    float2 p=clamp(uv*crop.zw,0.5,crop.zw-0.5);
    return src.SampleLevel(linearClamp,(crop.xy+p)*texel,0);
})";
        ComPtr<ID3DBlob> vs,ps,signature;
        if(FAILED(compile(shader,sizeof(shader)-1,"slots",nullptr,nullptr,"VS","vs_5_0",0,0,&vs,nullptr))||
           FAILED(compile(shader,sizeof(shader)-1,"slots",nullptr,nullptr,"PS","ps_5_0",0,0,&ps,nullptr)))return false;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable={1,&range};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants={0,0,6};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxLOD=D3D12_FLOAT32_MAX;
        D3D12_ROOT_SIGNATURE_DESC desc{2,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        if(FAILED(serialize(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&signature,nullptr))||
           FAILED(device->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC state{};
        state.pRootSignature=root.Get();state.VS={vs->GetBufferPointer(),vs->GetBufferSize()};state.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        state.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        state.SampleMask=UINT_MAX;state.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        state.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;state.RasterizerState.DepthClipEnable=TRUE;
        state.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        state.NumRenderTargets=1;state.RTVFormats[0]=format;state.SampleDesc.Count=1;
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,layerslots::MaxPlaces,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        if(FAILED(device->CreateGraphicsPipelineState(&state,IID_PPV_ARGS(&pipeline)))||
           FAILED(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&sources))))return false;
        heap={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        return SUCCEEDED(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&target)));
    }
    void Begin(ID3D12Device* device,ID3D12GraphicsCommandList* list,ID3D12Resource* image,DXGI_FORMAT format){
        auto rtv=target->GetCPUDescriptorHandleForHeapStart();
        D3D12_RENDER_TARGET_VIEW_DESC view{};view.Format=format;view.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
        device->CreateRenderTargetView(image,&view,rtv);
        list->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
        list->SetPipelineState(pipeline.Get());list->SetGraphicsRootSignature(root.Get());
        ID3D12DescriptorHeap* heaps[]={sources.Get()};list->SetDescriptorHeaps(1,heaps);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
    void Draw(ID3D12Device* device,ID3D12GraphicsCommandList* list,ID3D12Resource* src,DXGI_FORMAT format,
              int place,layerslots::Cell c,int x,int y,int w,int h){
        const auto d=src->GetDesc();
        auto cpu=sources->GetCPUDescriptorHandleForHeapStart();
        auto gpu=sources->GetGPUDescriptorHandleForHeapStart();
        const UINT offset=place*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        cpu.ptr+=offset;gpu.ptr+=offset;
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};view.Format=format;view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;view.Texture2D.MipLevels=1;
        device->CreateShaderResourceView(src,&view,cpu);
        list->SetGraphicsRootDescriptorTable(0,gpu);
        const float rect[]={float(x),float(y),float(w),float(h),1.f/float(d.Width),1.f/float(d.Height)};
        list->SetGraphicsRoot32BitConstants(1,6,rect,0);
        D3D12_VIEWPORT vp{float(c.x),float(c.y),float(c.w),float(c.h),0,1};
        D3D12_RECT sc{c.x,c.y,c.x+c.w,c.y+c.h};
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
        list->DrawInstanced(3,1,0,0);
    }
};
}
