#include "splitcam/SplitCompositorDX11.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace OuroborosSplitCam
{
    namespace
    {
        constexpr const char* kCompositeHLSL = R"HLSL(
Texture2D<float4> texLeft  : register(t0);
Texture2D<float4> texRight : register(t1);
SamplerState      linSamp  : register(s0);

cbuffer SplitParams : register(b0)
{
    float seamHalfUV;
    float screenW;
    float screenH;
    float pad0;
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

// Fullscreen triangle via SV_VertexID (no vertex buffer / input layout required)
VSOut VSMain(uint id : SV_VertexID)
{
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv  = uv;
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float4 PSMain(VSOut i) : SV_TARGET
{
    float x = i.uv.x;
    float dist = abs(x - 0.5);

    // Crisp 2px obsidian/antique-bronze Nordic center seam
    if (dist <= seamHalfUV)
    {
        float edge = saturate(dist / max(seamHalfUV, 1e-6));
        float3 bronze = float3(0.24, 0.21, 0.16);
        float3 obsidian = float3(0.03, 0.035, 0.04);
        return float4(lerp(obsidian, bronze, edge * 0.65), 1.0);
    }

    if (x < 0.5)
    {
        // Left Half [0 .. 0.5] -> Player 2 camera (2x horizontal SSAA downsample)
        float2 suv = float2(saturate(x * 2.0), i.uv.y);
        return float4(texLeft.SampleLevel(linSamp, suv, 0).rgb, 1.0);
    }
    else
    {
        // Right Half [0.5 .. 1.0] -> Player 1 camera (2x horizontal SSAA downsample)
        float2 suv = float2(saturate((x - 0.5) * 2.0), i.uv.y);
        return float4(texRight.SampleLevel(linSamp, suv, 0).rgb, 1.0);
    }
}
)HLSL";

        struct alignas(16) SplitCBData
        {
            float seamHalfUV;
            float screenW;
            float screenH;
            float pad0;
        };

        DXGI_FORMAT MakeSrvSafeFormat(DXGI_FORMAT fmt)
        {
            switch (fmt) {
            case DXGI_FORMAT_R8G8B8A8_TYPELESS:   return DXGI_FORMAT_R8G8B8A8_UNORM;
            case DXGI_FORMAT_B8G8R8A8_TYPELESS:   return DXGI_FORMAT_B8G8R8A8_UNORM;
            case DXGI_FORMAT_R10G10B10A2_TYPELESS:return DXGI_FORMAT_R10G10B10A2_UNORM;
            case DXGI_FORMAT_R16G16B16A16_TYPELESS:return DXGI_FORMAT_R16G16B16A16_FLOAT;
            default:                              return fmt;
            }
        }

        // RAII full D3D11 pipeline state saver/restorer so Community Shaders,
        // Scaleform HUD, and ImGui NEVER see dirty GPU state.
        class D3D11StateGuard
        {
        public:
            explicit D3D11StateGuard(ID3D11DeviceContext* a_ctx) : ctx(a_ctx)
            {
                if (!ctx) return;
                ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
                numVP = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
                ctx->RSGetViewports(&numVP, vps);
                numSc = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
                ctx->RSGetScissorRects(&numSc, scissors);
                ctx->IAGetInputLayout(&il);
                ctx->IAGetPrimitiveTopology(&topo);
                ctx->VSGetShader(&vs, vsInst, &vsCount);
                ctx->PSGetShader(&ps, psInst, &psCount);
                ctx->GSGetShader(&gs, gsInst, &gsCount);
                ctx->HSGetShader(&hs, hsInst, &hsCount);
                ctx->DSGetShader(&ds, dsInst, &dsCount);
                ctx->PSGetShaderResources(0, 2, psSRVs);
                ctx->PSGetSamplers(0, 1, &psSamp);
                ctx->PSGetConstantBuffers(0, 1, &psCB);
                ctx->OMGetBlendState(&blend, blendFactor, &sampleMask);
                ctx->RSGetState(&rast);
                ctx->OMGetDepthStencilState(&dss, &stencilRef);
            }

            ~D3D11StateGuard()
            {
                if (!ctx) return;
                // Unbind SRVs before restoring RTVs to avoid DX11 hazard warnings
                ID3D11ShaderResourceView* nullSRVs[2] = { nullptr, nullptr };
                ctx->PSSetShaderResources(0, 2, nullSRVs);

                ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, dsv);
                ctx->RSSetViewports(numVP, vps);
                ctx->RSSetScissorRects(numSc, scissors);
                ctx->IASetInputLayout(il);
                ctx->IASetPrimitiveTopology(topo);
                ctx->VSSetShader(vs, vsInst, vsCount);
                ctx->PSSetShader(ps, psInst, psCount);
                ctx->GSSetShader(gs, gsInst, gsCount);
                ctx->HSSetShader(hs, hsInst, hsCount);
                ctx->DSSetShader(ds, dsInst, dsCount);
                ctx->PSSetShaderResources(0, 2, psSRVs);
                ctx->PSSetSamplers(0, 1, &psSamp);
                ctx->PSSetConstantBuffers(0, 1, &psCB);
                ctx->OMSetBlendState(blend, blendFactor, sampleMask);
                ctx->RSSetState(rast);
                ctx->OMSetDepthStencilState(dss, stencilRef);

                for (auto*& r : rtvs) if (r) r->Release();
                if (dsv) dsv->Release();
                if (il) il->Release();
                if (vs) vs->Release();
                if (ps) ps->Release();
                if (gs) gs->Release();
                if (hs) hs->Release();
                if (ds) ds->Release();
                for (UINT i = 0; i < vsCount; ++i) if (vsInst[i]) vsInst[i]->Release();
                for (UINT i = 0; i < psCount; ++i) if (psInst[i]) psInst[i]->Release();
                for (UINT i = 0; i < gsCount; ++i) if (gsInst[i]) gsInst[i]->Release();
                for (UINT i = 0; i < hsCount; ++i) if (hsInst[i]) hsInst[i]->Release();
                for (UINT i = 0; i < dsCount; ++i) if (dsInst[i]) dsInst[i]->Release();
                for (auto*& s : psSRVs) if (s) s->Release();
                if (psSamp) psSamp->Release();
                if (psCB) psCB->Release();
                if (blend) blend->Release();
                if (rast) rast->Release();
                if (dss) dss->Release();
            }

        private:
            ID3D11DeviceContext* ctx{};
            ID3D11RenderTargetView* rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
            ID3D11DepthStencilView* dsv{};
            UINT numVP{ 0 }, numSc{ 0 };
            D3D11_VIEWPORT vps[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
            D3D11_RECT scissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
            ID3D11InputLayout* il{};
            D3D11_PRIMITIVE_TOPOLOGY topo{};
            ID3D11VertexShader* vs{};
            ID3D11PixelShader* ps{};
            ID3D11GeometryShader* gs{};
            ID3D11HullShader* hs{};
            ID3D11DomainShader* ds{};
            ID3D11ClassInstance* vsInst[256]{}; UINT vsCount{ 256 };
            ID3D11ClassInstance* psInst[256]{}; UINT psCount{ 256 };
            ID3D11ClassInstance* gsInst[256]{}; UINT gsCount{ 256 };
            ID3D11ClassInstance* hsInst[256]{}; UINT hsCount{ 256 };
            ID3D11ClassInstance* dsInst[256]{}; UINT dsCount{ 256 };
            ID3D11ShaderResourceView* psSRVs[2]{};
            ID3D11SamplerState* psSamp{};
            ID3D11Buffer* psCB{};
            ID3D11BlendState* blend{};
            float blendFactor[4]{};
            UINT sampleMask{ 0xFFFFFFFFu };
            ID3D11RasterizerState* rast{};
            ID3D11DepthStencilState* dss{};
            UINT stencilRef{ 0 };
        };
    }

    struct SplitCompositorDX11::Impl
    {
        ID3D11Device*                  boundDevice{ nullptr };
        ComPtr<ID3D11VertexShader>     vs;
        ComPtr<ID3D11PixelShader>      ps;
        ComPtr<ID3D11SamplerState>     sampler;
        ComPtr<ID3D11BlendState>       blendOpaque;
        ComPtr<ID3D11RasterizerState>  rastNoCull;
        ComPtr<ID3D11DepthStencilState>dssDisabled;
        ComPtr<ID3D11Buffer>           cb;

        std::uint32_t texW{ 0 };
        std::uint32_t texH{ 0 };
        DXGI_FORMAT   texFmt{ DXGI_FORMAT_UNKNOWN };
        ComPtr<ID3D11Texture2D>          viewTex[2];
        ComPtr<ID3D11ShaderResourceView> viewSRV[2];
    };

    SplitCompositorDX11& SplitCompositorDX11::Get()
    {
        static SplitCompositorDX11 inst;
        return inst;
    }

    bool SplitCompositorDX11::EnsurePipeline(ID3D11Device* a_device)
    {
        if (!a_device) return false;
        if (!m_impl) m_impl = new Impl();
        if (m_impl->boundDevice == a_device && m_impl->vs && m_impl->ps) {
            return true;
        }

        // Device changed or first init -> rebuild pipeline cleanly
        *m_impl = Impl{};
        m_impl->boundDevice = a_device;

        ComPtr<ID3DBlob> vsBlob, psBlob, errBlob;
        const UINT flags = D3DCOMPILE_OPTIMIZATION_LEVEL3;
        HRESULT hr = ::D3DCompile(kCompositeHLSL, std::strlen(kCompositeHLSL),
            "SplitComposite", nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vsBlob, &errBlob);
        if (FAILED(hr) || !vsBlob) {
            logger::error("[SplitCam-DX11] VS compile failed: 0x{:08X}", static_cast<std::uint32_t>(hr));
            return false;
        }
        hr = ::D3DCompile(kCompositeHLSL, std::strlen(kCompositeHLSL),
            "SplitComposite", nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &psBlob, &errBlob);
        if (FAILED(hr) || !psBlob) {
            logger::error("[SplitCam-DX11] PS compile failed: 0x{:08X}", static_cast<std::uint32_t>(hr));
            return false;
        }

        if (FAILED(a_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_impl->vs)) ||
            FAILED(a_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_impl->ps))) {
            logger::error("[SplitCam-DX11] CreateShader failed");
            return false;
        }

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(a_device->CreateSamplerState(&sd, &m_impl->sampler))) return false;

        D3D11_BLEND_DESC bd{};
        bd.RenderTarget[0].BlendEnable = FALSE;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(a_device->CreateBlendState(&bd, &m_impl->blendOpaque))) return false;

        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = FALSE;
        rd.ScissorEnable = FALSE;
        if (FAILED(a_device->CreateRasterizerState(&rd, &m_impl->rastNoCull))) return false;

        D3D11_DEPTH_STENCIL_DESC dsd{};
        dsd.DepthEnable = FALSE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsd.StencilEnable = FALSE;
        if (FAILED(a_device->CreateDepthStencilState(&dsd, &m_impl->dssDisabled))) return false;

        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = sizeof(SplitCBData);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(a_device->CreateBuffer(&cbd, nullptr, &m_impl->cb))) return false;

        logger::info("[SplitCam-DX11] Split-screen composite pipeline compiled cleanly");
        return true;
    }

    bool SplitCompositorDX11::EnsureViewTextures(
        ID3D11Device* a_device, std::uint32_t a_w, std::uint32_t a_h, std::uint32_t a_dxgiFmt)
    {
        const auto fmt = static_cast<DXGI_FORMAT>(a_dxgiFmt);
        if (m_impl->texW == a_w && m_impl->texH == a_h && m_impl->texFmt == fmt &&
            m_impl->viewTex[0] && m_impl->viewTex[1] && m_impl->viewSRV[0] && m_impl->viewSRV[1]) {
            return true;
        }

        m_impl->viewTex[0].Reset();
        m_impl->viewTex[1].Reset();
        m_impl->viewSRV[0].Reset();
        m_impl->viewSRV[1].Reset();

        D3D11_TEXTURE2D_DESC td{};
        td.Width = a_w;
        td.Height = a_h;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = fmt;
        td.SampleDesc.Count = 1;
        td.SampleDesc.Quality = 0;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
        srvd.Format = MakeSrvSafeFormat(fmt);
        srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvd.Texture2D.MostDetailedMip = 0;
        srvd.Texture2D.MipLevels = 1;

        for (int i = 0; i < 2; ++i) {
            if (FAILED(a_device->CreateTexture2D(&td, nullptr, &m_impl->viewTex[i]))) {
                logger::error("[SplitCam-DX11] CreateTexture2D[{}] failed ({}x{}, fmt={})", i, a_w, a_h, a_dxgiFmt);
                return false;
            }
            if (FAILED(a_device->CreateShaderResourceView(m_impl->viewTex[i].Get(), &srvd, &m_impl->viewSRV[i]))) {
                logger::error("[SplitCam-DX11] CreateSRV[{}] failed (fmt={})", i, static_cast<int>(srvd.Format));
                return false;
            }
        }

        m_impl->texW = a_w;
        m_impl->texH = a_h;
        m_impl->texFmt = fmt;
        logger::info("[SplitCam-DX11] Allocated dual view textures: {}x{} (DXGI_FORMAT={})", a_w, a_h, a_dxgiFmt);
        return true;
    }

    bool SplitCompositorDX11::CaptureOnly(
        ID3D11Device*        a_device,
        ID3D11DeviceContext* a_context,
        IDXGISwapChain*      a_swapChain,
        int                  a_viewIdx,
        bool                 a_seedBoth)
    {
        if (!a_device || !a_context || !a_swapChain) return false;
        if (!EnsurePipeline(a_device)) return false;

        ComPtr<ID3D11Texture2D> backBuffer;
        if (FAILED(a_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))) ||
            !backBuffer) {
            return false;
        }

        D3D11_TEXTURE2D_DESC bbDesc{};
        backBuffer->GetDesc(&bbDesc);
        if (bbDesc.Width < 320 || bbDesc.Height < 240) return false;
        if (bbDesc.SampleDesc.Count > 1) return false;

        if (!EnsureViewTextures(a_device, bbDesc.Width, bbDesc.Height, static_cast<std::uint32_t>(bbDesc.Format))) {
            return false;
        }

        const int slot = (a_viewIdx == 0) ? 0 : 1;
        a_context->CopyResource(m_impl->viewTex[slot].Get(), backBuffer.Get());
        if (a_seedBoth) {
            a_context->CopyResource(m_impl->viewTex[1 - slot].Get(), backBuffer.Get());
        }
        return true;
    }

    bool SplitCompositorDX11::CaptureAndComposite(
        ID3D11Device*        a_device,
        ID3D11DeviceContext* a_context,
        IDXGISwapChain*      a_swapChain,
        int                  a_viewIdx,
        bool                 a_seedBoth,
        float                a_seamPixels)
    {
        if (!a_device || !a_context || !a_swapChain) return false;
        if (!EnsurePipeline(a_device)) return false;

        ComPtr<ID3D11Texture2D> backBuffer;
        if (FAILED(a_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))) ||
            !backBuffer) {
            return false;
        }

        D3D11_TEXTURE2D_DESC bbDesc{};
        backBuffer->GetDesc(&bbDesc);
        if (bbDesc.Width < 320 || bbDesc.Height < 240) return false;
        if (bbDesc.SampleDesc.Count > 1) return false; // swapchain buffer 0 is single-sample in Skyrim SE

        if (!EnsureViewTextures(a_device, bbDesc.Width, bbDesc.Height, static_cast<std::uint32_t>(bbDesc.Format))) {
            return false;
        }

        const int slot = (a_viewIdx == 0) ? 0 : 1;

        // 1. Capture finished 3D world frame for active player into persistent GPU texture
        a_context->CopyResource(m_impl->viewTex[slot].Get(), backBuffer.Get());
        if (a_seedBoth) {
            a_context->CopyResource(m_impl->viewTex[1 - slot].Get(), backBuffer.Get());
        }

        // Create flip-model & HDR/typeless-safe RTV for the current swapchain backbuffer
        D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};
        rtvDesc.Format = MakeSrvSafeFormat(bbDesc.Format);
        rtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        rtvDesc.Texture2D.MipSlice = 0;
        ComPtr<ID3D11RenderTargetView> bbRTV;
        HRESULT rtvHr = a_device->CreateRenderTargetView(backBuffer.Get(), &rtvDesc, &bbRTV);
        if (FAILED(rtvHr) || !bbRTV) {
            rtvHr = a_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &bbRTV);
        }
        if (FAILED(rtvHr) || !bbRTV) {
            static bool s_loggedRtvErr = false;
            if (!s_loggedRtvErr) {
                s_loggedRtvErr = true;
                logger::error("[SplitCam-DX11] CreateRenderTargetView failed: 0x{:08X} (fmt={}, {}x{})",
                    static_cast<std::uint32_t>(rtvHr), static_cast<int>(bbDesc.Format), bbDesc.Width, bbDesc.Height);
            }
            return false;
        }

        // 2. Save 100% of D3D11 pipeline state, composite Left (P2) + Right (P1), restore state
        D3D11StateGuard guard(a_context);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(a_context->Map(m_impl->cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            SplitCBData params{};
            params.seamHalfUV = (std::max)(0.0f, a_seamPixels * 0.5f) / static_cast<float>(bbDesc.Width);
            params.screenW = static_cast<float>(bbDesc.Width);
            params.screenH = static_cast<float>(bbDesc.Height);
            std::memcpy(mapped.pData, &params, sizeof(params));
            a_context->Unmap(m_impl->cb.Get(), 0);
        }

        ID3D11RenderTargetView* rtvArr[1] = { bbRTV.Get() };
        a_context->OMSetRenderTargets(1, rtvArr, nullptr);

        D3D11_VIEWPORT vp{};
        vp.TopLeftX = 0.0f;
        vp.TopLeftY = 0.0f;
        vp.Width = static_cast<float>(bbDesc.Width);
        vp.Height = static_cast<float>(bbDesc.Height);
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        a_context->RSSetViewports(1, &vp);

        a_context->IASetInputLayout(nullptr);
        a_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        a_context->VSSetShader(m_impl->vs.Get(), nullptr, 0);
        a_context->PSSetShader(m_impl->ps.Get(), nullptr, 0);
        a_context->GSSetShader(nullptr, nullptr, 0);
        a_context->HSSetShader(nullptr, nullptr, 0);
        a_context->DSSetShader(nullptr, nullptr, 0);

        ID3D11ShaderResourceView* srvs[2] = { m_impl->viewSRV[0].Get(), m_impl->viewSRV[1].Get() };
        a_context->PSSetShaderResources(0, 2, srvs);
        ID3D11SamplerState* samps[1] = { m_impl->sampler.Get() };
        a_context->PSSetSamplers(0, 1, samps);
        ID3D11Buffer* cbs[1] = { m_impl->cb.Get() };
        a_context->PSSetConstantBuffers(0, 1, cbs);

        const float bf[4] = { 0, 0, 0, 0 };
        a_context->OMSetBlendState(m_impl->blendOpaque.Get(), bf, 0xFFFFFFFFu);
        a_context->RSSetState(m_impl->rastNoCull.Get());
        a_context->OMSetDepthStencilState(m_impl->dssDisabled.Get(), 0);

        // Single fullscreen triangle draws Left = P2, Right = P1, Center = Nordic seam!
        a_context->Draw(3, 0);
        return true;
    }

    void SplitCompositorDX11::ResetTextures()
    {
        if (!m_impl) return;
        m_impl->viewTex[0].Reset();
        m_impl->viewTex[1].Reset();
        m_impl->viewSRV[0].Reset();
        m_impl->viewSRV[1].Reset();
        m_impl->texW = 0;
        m_impl->texH = 0;
        m_impl->texFmt = DXGI_FORMAT_UNKNOWN;
    }

    void SplitCompositorDX11::Shutdown()
    {
        if (m_impl) {
            delete m_impl;
            m_impl = nullptr;
        }
    }
}
