// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "dx11_types.h"
#include "src/render/video_render_frame.h"
#include <map>
#include <memory>
#include <optional>

namespace livekit {
namespace dx11 {

struct UserGpuResource {
    PixelFormatType format{PixelFormatType::Unknown};
    int width{0};
    int height{0};
    VideoRotation rotation{VideoRotation::VIDEO_ROTATION_0};
    render::RenderColorSpace color_space{};

    // I420: Y, U, V; NV12: Y, UV; RGBA: Texture
    ComPtr<ID3D11Texture2D> textures[3];
    ComPtr<ID3D11ShaderResourceView> srvs[3];
    UINT srv_count{0};

    void Release() {
        for (int i = 0; i < 3; ++i) {
            textures[i].Reset();
            srvs[i].Reset();
        }
        srv_count = 0;
        format = PixelFormatType::Unknown;
        width = 0;
        height = 0;
        rotation = VideoRotation::VIDEO_ROTATION_0;
        color_space = {};
    }
};

class Dx11TexturePool {
public:
    Dx11TexturePool();
    ~Dx11TexturePool();

    // Owner/UI thread only; capture threads submit to the host mailbox.
    void PostFrame(const std::string& identity, render::VideoRenderFrame::Ptr frame);

    // Clean up when participant leaves or turns off camera
    void RemoveUser(const std::string& identity);
    void Clear();

    // Render thread call: check and upload dirty frames to GPU memory
    void UploadPendingFrames(ID3D11Device* device, ID3D11DeviceContext* context);

    // Get ready GPU resources for a specific user
    const UserGpuResource* GetUserResource(const std::string& identity) const;

    bool HasUserVideo(const std::string& identity) const;

private:
    bool EnsureGpuTexture(ID3D11Device* device, UserGpuResource& res, PixelFormatType format, int width, int height);

    // Per-stream latest frame, only populated by the bounded host bindings.
    std::map<std::string, render::VideoRenderFrame::Ptr> pending_frames_;

    // GPU resource table owned by the render thread
    std::map<std::string, UserGpuResource> gpu_resources_;
};

} // namespace dx11
} // namespace livekit
