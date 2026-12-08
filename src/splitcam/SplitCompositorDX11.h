#pragma once

#include <cstdint>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;

namespace OuroborosSplitCam
{
    // Zero-allocation steady-state D3D11 compositor for alternating-view split-screen.
    // Captures the finished 3D world from SwapChain buffer 0 into texView[viewIdx]
    // (0 = Left viewport, 1 = Right viewport), then composites both halves side-by-side
    // onto the backbuffer right BEFORE Scaleform HUD & ImGui UI draw.
    class SplitCompositorDX11
    {
    public:
        static SplitCompositorDX11& Get();

        // Capture finished 3D world from backbuffer into view slot (0 = Left, 1 = Right) without compositing yet.
        // Used after Pass 1 of double-pass full-FPS split-screen.
        bool CaptureOnly(
            ID3D11Device*        a_device,
            ID3D11DeviceContext* a_context,
            IDXGISwapChain*      a_swapChain,
            int                  a_viewIdx,
            bool                 a_seedBoth);

        // Capture backbuffer into view slot (0 = Left, 1 = Right) and composite both views.
        // a_seedBoth: on the very first frame after enabling split-screen, seed both slots so
        // the other half never flashes black.
        bool CaptureAndComposite(
            ID3D11Device*        a_device,
            ID3D11DeviceContext* a_context,
            IDXGISwapChain*      a_swapChain,
            int                  a_viewIdx,
            bool                 a_seedBoth,
            float                a_seamPixels = 2.0f);

        void ResetTextures();
        void Shutdown();

    private:
        SplitCompositorDX11() = default;
        ~SplitCompositorDX11() { Shutdown(); }

        bool EnsurePipeline(ID3D11Device* a_device);
        bool EnsureViewTextures(ID3D11Device* a_device, std::uint32_t a_w, std::uint32_t a_h, std::uint32_t a_dxgiFmt);

        struct Impl;
        Impl* m_impl{ nullptr };
    };
}
