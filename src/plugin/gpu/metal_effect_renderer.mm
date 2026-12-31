// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/gpu/metal_effect_renderer.h"

#if defined(__APPLE__)

#include <TargetConditionals.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

#if __has_feature(objc_arc)
#define COHAVORA_MTL_RETAIN(obj) (obj)
#define COHAVORA_MTL_RELEASE(obj) \
    do {                          \
        (obj) = nil;              \
    } while (0)
#else
#define COHAVORA_MTL_RETAIN(obj) [(obj) retain]
#define COHAVORA_MTL_RELEASE(obj) \
    do {                          \
        if ((obj) != nil) {       \
            [(obj) release];      \
            (obj) = nil;          \
        }                         \
    } while (0)
#endif

namespace cohavora::plugin {
namespace {

// Single-source MSL shaders generated at build time from metal_effect_shaders.metal.
#include "metal_effect_shaders_msl.inc"

constexpr uint32_t kAsyncInferMaxLongEdge = 640;
constexpr uint32_t kAsyncInferPoolSlots = 2;

struct alignas(16) Pass1Uniforms {
    float yuv_row0[4]{};
    float yuv_row1[4]{};
    float yuv_row2[4]{};
    float yuv_offset[4]{};
    float beauty_params[4]{};
    float lut_params[4]{};
    float frame_size[4]{};
    uint32_t meta_counts[4]{};
    float extra_beauty[4]{};
    float adaptive_params[4]{};
    float extra_flags[4]{};
    float ellipses[12][4]{};
    float ellipse_trig[12][4]{};
};
static_assert(sizeof(Pass1Uniforms) == 560, "Pass1Uniforms layout must match MSL");

struct alignas(16) Pass2Uniforms {
    float eye_warps[4][4]{};
    float frame_info[4]{};
};

struct alignas(16) KawaseUniforms {
    float k_params[4]{};
};

struct alignas(16) Pass3Uniforms {
    float bg_params[4]{};
    float tex_info[4]{};
    float bg_uv_xform[4]{};
    float flags[4]{};
};

struct alignas(16) Nv12Uniforms {
    float nv12_params[4]{};
};

struct RenderTarget2D {
    id<MTLTexture> texture = nil;
    uint32_t width = 0;
    uint32_t height = 0;
    MTLPixelFormat format = MTLPixelFormatInvalid;

    void Reset() noexcept {
        COHAVORA_MTL_RELEASE(texture);
        width = 0;
        height = 0;
        format = MTLPixelFormatInvalid;
    }
};

struct DynamicTexture2D {
    id<MTLTexture> texture = nil;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t revision = 0;
    MTLPixelFormat format = MTLPixelFormatInvalid;

    void Reset() noexcept {
        COHAVORA_MTL_RELEASE(texture);
        width = 0;
        height = 0;
        revision = 0;
        format = MTLPixelFormatInvalid;
    }
};

struct ReaderEventRecord {
    id<MTLSharedEvent> event = nil;
    uint64_t value = 0;

    void Reset() noexcept {
        COHAVORA_MTL_RELEASE(event);
        value = 0;
    }
};

struct SlotLeaseState {
    std::mutex mutex;
    bool in_use = false;
    bool discard_buffer = false;
    CVPixelBufferRef pending_release_pb = nullptr;
    std::array<ReaderEventRecord, 4> readers{};

    ~SlotLeaseState() {
        if (pending_release_pb) {
            CVPixelBufferRelease(pending_release_pb);
            pending_release_pb = nullptr;
        }
        for (auto& r : readers) {
            r.Reset();
        }
    }
};

struct SlotReleaseProxy {
    std::shared_ptr<SlotLeaseState> state;
    CVPixelBufferRef pixel_buffer = nullptr;
    // Retain MTLSharedEvent until refcount hits 0 so pool teardown/Shutdown cannot
    // leave in-flight ready_sync.handle dangling.
    id<MTLSharedEvent> ready_event = nil;
    std::atomic<uint32_t> refcount{1};

    ~SlotReleaseProxy() noexcept {
        if (pixel_buffer) {
            CVPixelBufferRelease(pixel_buffer);
            pixel_buffer = nullptr;
        }
        COHAVORA_MTL_RELEASE(ready_event);
    }
};

void DrainSlotCompletedPendingLocked(SlotLeaseState& st) noexcept {
    if (!st.pending_release_pb) {
        return;
    }
    bool all_done = true;
    for (auto& r : st.readers) {
        if (r.event != nil) {
            if (r.event.signaledValue >= r.value) {
                r.Reset();
            } else {
                all_done = false;
            }
        }
    }
    if (all_done) {
        CVPixelBufferRelease(st.pending_release_pb);
        st.pending_release_pb = nullptr;
    }
}

void ReleasePooledFrameCallback(void* owner, const lk_native_sync_token* retirement_sync) {
    auto* proxy = static_cast<SlotReleaseProxy*>(owner);
    if (!proxy) {
        return;
    }
    CVPixelBufferRef pb_to_release = proxy->pixel_buffer;
    proxy->pixel_buffer = nullptr;

    if (proxy->state) {
        std::lock_guard<std::mutex> lock(proxy->state->mutex);
        proxy->state->in_use = false;
        DrainSlotCompletedPendingLocked(*proxy->state);

        if (!retirement_sync ||
            retirement_sync->struct_size != sizeof(lk_native_sync_token) ||
            retirement_sync->sync_kind != LK_NATIVE_SYNC_METAL_SHARED_EVENT ||
            retirement_sync->handle == 0 ||
            retirement_sync->value == 0) {
            // Contract invariant #3: if consumer omits retirement_sync, mark slot retired and wait
            // before reusing its underlying allocation slot.
            proxy->state->discard_buffer = true;
            if (pb_to_release) {
                if (proxy->state->pending_release_pb) {
                    CVPixelBufferRelease(proxy->state->pending_release_pb);
                }
                proxy->state->pending_release_pb = pb_to_release;
                pb_to_release = nullptr;
            }
        } else {
            id<MTLSharedEvent> ev =
                (__bridge id<MTLSharedEvent>)reinterpret_cast<void*>(retirement_sync->handle);
            bool recorded = false;
            for (auto& r : proxy->state->readers) {
                if (r.event == ev) {
                    r.value = std::max(r.value, retirement_sync->value);
                    recorded = true;
                    break;
                }
            }
            if (!recorded) {
                for (auto& r : proxy->state->readers) {
                    if (r.event == nil || r.event.signaledValue >= r.value) {
                        COHAVORA_MTL_RELEASE(r.event);
                        r.event = COHAVORA_MTL_RETAIN(ev);
                        r.value = retirement_sync->value;
                        recorded = true;
                        break;
                    }
                }
            }
            if (!recorded) {
                proxy->state->discard_buffer = true;
            }
            if (pb_to_release) {
                if (ev.signaledValue >= retirement_sync->value) {
                    CVPixelBufferRelease(pb_to_release);
                    pb_to_release = nullptr;
                } else {
                    if (proxy->state->pending_release_pb) {
                        CVPixelBufferRelease(proxy->state->pending_release_pb);
                    }
                    proxy->state->pending_release_pb = pb_to_release;
                    pb_to_release = nullptr;
                }
            }
        }
    }

    if (pb_to_release) {
        CVPixelBufferRelease(pb_to_release);
    }
    if (proxy->refcount.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
        delete proxy;
    }
}

struct OutputPoolSlot {
    id<MTLSharedEvent> ready_event = nil;
    uint64_t ready_sequence = 0;
    uint64_t allocation_id = 0;
    std::shared_ptr<SlotLeaseState> lease_state;

    void Reset() noexcept {
        COHAVORA_MTL_RELEASE(ready_event);
        ready_sequence = 0;
        allocation_id = 0;
        if (lease_state) {
            std::lock_guard<std::mutex> lock(lease_state->mutex);
            if (lease_state->pending_release_pb) {
                CVPixelBufferRelease(lease_state->pending_release_pb);
                lease_state->pending_release_pb = nullptr;
            }
            for (auto& r : lease_state->readers) {
                r.Reset();
            }
            lease_state->in_use = false;
            lease_state->discard_buffer = false;
        }
        lease_state.reset();
    }
};

std::atomic<uint64_t> g_next_allocation_id{1};

// Thread-safe lifetime-decoupled mailbox holding the latest completed aspect-preserving BGRA CVPixelBuffer
// produced by the dual-slot IOSurface async inference pool.
struct AsyncInferInbox {
    std::mutex mutex;
    bool shutdown = false;
    uint64_t generation = 0;
    CVPixelBufferRef ready_pb = nullptr;
    int64_t ready_timestamp_us = 0;
    uint32_t ready_rotation_degrees = 0;
    uint64_t ready_allocation_id = 0;

    ~AsyncInferInbox() {
        if (ready_pb) {
            CVPixelBufferRelease(ready_pb);
            ready_pb = nullptr;
        }
    }
};

struct OwnedCvPixelBuffer {
    CVPixelBufferRef pb = nullptr;
    explicit OwnedCvPixelBuffer(CVPixelBufferRef p) noexcept : pb(p) {}
    ~OwnedCvPixelBuffer() {
        if (pb) {
            CVPixelBufferRelease(pb);
            pb = nullptr;
        }
    }
    CVPixelBufferRef ReleaseOwnership() noexcept {
        CVPixelBufferRef out = pb;
        pb = nullptr;
        return out;
    }
    OwnedCvPixelBuffer(const OwnedCvPixelBuffer&) = delete;
    OwnedCvPixelBuffer& operator=(const OwnedCvPixelBuffer&) = delete;
};

void ReleaseAsyncInferPixelBufferCallback(
    void* owner,
    const lk_native_sync_token* /*retirement_sync*/) noexcept {
    if (owner) {
        CFRelease(owner);
    }
}

void FillYuvMatrix(uint32_t color_matrix, uint32_t color_range, Pass1Uniforms& u) noexcept {
    const uint32_t matrix = (color_matrix == 0) ? 1u : color_matrix;
    const bool full_range = (color_range == 2u);

    std::memset(u.yuv_row0, 0, sizeof(u.yuv_row0));
    std::memset(u.yuv_row1, 0, sizeof(u.yuv_row1));
    std::memset(u.yuv_row2, 0, sizeof(u.yuv_row2));
    u.yuv_offset[0] = full_range ? 0.0f : -16.0f / 255.0f;
    u.yuv_offset[1] = -0.5f;
    u.yuv_offset[2] = -0.5f;
    u.yuv_offset[3] = 0.0f;

    switch (matrix) {
        case 2: // BT.709
            u.yuv_row0[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row0[2] = full_range ? 1.574800f : 1.792741f;
            u.yuv_row1[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row1[1] = full_range ? -0.187324f : -0.213249f;
            u.yuv_row1[2] = full_range ? -0.468124f : -0.532909f;
            u.yuv_row2[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row2[1] = full_range ? 1.855600f : 2.112402f;
            break;
        case 3: // BT.2020 NCL
            u.yuv_row0[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row0[2] = full_range ? 1.474600f : 1.678674f;
            u.yuv_row1[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row1[1] = full_range ? -0.164553f : -0.187326f;
            u.yuv_row1[2] = full_range ? -0.571353f : -0.650424f;
            u.yuv_row2[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row2[1] = full_range ? 1.881400f : 2.141772f;
            break;
        case 1: // BT.601
        default:
            u.yuv_row0[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row0[2] = full_range ? 1.402000f : 1.596027f;
            u.yuv_row1[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row1[1] = full_range ? -0.344136f : -0.391762f;
            u.yuv_row1[2] = full_range ? -0.714136f : -0.812968f;
            u.yuv_row2[0] = full_range ? 1.0f : 1.164383f;
            u.yuv_row2[1] = full_range ? 1.772000f : 2.017232f;
            break;
    }
}

void WriteEllipse(
    const FeatureProtectionEllipse& ell,
    float* out_xyzw,
    float* out_trig) noexcept {
    out_xyzw[0] = ell.center_x;
    out_xyzw[1] = ell.center_y;
    out_xyzw[2] = ell.radius_x;
    out_xyzw[3] = ell.radius_y;
    if (ell.radius_x > 1e-5f && ell.radius_y > 1e-5f) {
        out_trig[0] = std::cos(ell.angle_rad);
        out_trig[1] = std::sin(ell.angle_rad);
        out_trig[2] = 1.0f / ell.radius_x;
        out_trig[3] = 1.0f / ell.radius_y;
    } else {
        out_trig[0] = 1.0f;
        out_trig[1] = 0.0f;
        out_trig[2] = 0.0f;
        out_trig[3] = 0.0f;
    }
}

uint32_t InferLutGridSize(const EffectImageInput& lut) noexcept {
    if (lut.lut_grid_size >= 16u) {
        return lut.lut_grid_size;
    }
    if (lut.width == 512u && lut.height == 512u) {
        return 64u;
    }
    if (lut.height >= 16u && lut.width == lut.height * lut.height) {
        return lut.height;
    }
    return 64u;
}

float ComputeFaceAreaScale(const FaceReshapeMeshOutput* mesh) noexcept {
    if (!mesh || mesh->active_face_count == 0u) {
        return 1.0f;
    }
    const uint32_t n = std::min(mesh->active_face_count, kMaxReshapeFaces);
    float max_area = 0.0f;
    for (uint32_t f = 0; f < n; ++f) {
        max_area = std::max(max_area, mesh->faces[f].bounding_area);
    }
    if (max_area <= 1e-5f) {
        return 1.0f;
    }
    const float t = std::clamp((max_area - 0.003f) / (0.022f - 0.003f), 0.0f, 1.0f);
    const float smooth_t = t * t * (3.0f - 2.0f * t);
    return 0.55f + 0.45f * smooth_t;
}

EffectFrameParams ConvertRenderInputToFrameParams(const VideoEffectRenderInput& in) noexcept {
    EffectFrameParams p{};
    p.config = in.config;
    p.reshape_mesh = in.reshape_mesh;
    p.segmentation_mask = {
        in.segmentation_mask.data,
        in.segmentation_mask.width,
        in.segmentation_mask.height,
        in.segmentation_mask.stride_bytes,
        in.segmentation_mask.revision,
    };
    p.semantic_face_mask = {
        in.semantic_face_mask.rgba_data,
        in.semantic_face_mask.width,
        in.semantic_face_mask.height,
        in.semantic_face_mask.stride_bytes,
        in.semantic_face_mask.revision,
        0u,
    };
    p.background_image = {
        in.background_image.rgba_data,
        in.background_image.width,
        in.background_image.height,
        in.background_image.stride_bytes,
        in.background_image.revision,
        0u,
    };
    p.lut_image = {
        in.lut_image.rgba_data,
        in.lut_image.width,
        in.lut_image.height,
        in.lut_image.stride_bytes,
        in.lut_image.revision,
        0u,
    };
    p.color_matrix = 1u;
    p.color_range = 1u;
    p.output_path = LK_NATIVE_PATH_ENCODE_INPUT;
    p.tracking_confidence_fade = in.tracking_confidence_fade;
    p.backlight_lift = in.backlight_lift;
    p.estimated_noise = in.estimated_noise;
    p.virtual_bg_privacy_shield = in.virtual_bg_privacy_shield;
    p.request_async_inference_sample = in.request_async_inference_sample;
    return p;
}

} // namespace

struct MetalEffectRenderer::Impl {
    mutable std::mutex mutex;
    bool initialized = false;
    EffectRenderDiagnostics diag{};

    id<MTLDevice> device = nil;
    id<MTLCommandQueue> command_queue = nil;
    id<MTLSamplerState> linear_clamp = nil;
    CVMetalTextureCacheRef texture_cache = nullptr;

    id<MTLRenderPipelineState> pso_decode_input_bgra = nil;
    id<MTLRenderPipelineState> pso_prepass_skin_down = nil;
    id<MTLRenderPipelineState> pso_prepass_skin_guided = nil;
    id<MTLRenderPipelineState> pso_pass1 = nil;
    id<MTLRenderPipelineState> pso_pass2_color_only = nil;
    id<MTLRenderPipelineState> pso_pass2_mrt = nil;
    id<MTLRenderPipelineState> pso_mask_ema = nil;
    id<MTLRenderPipelineState> pso_kawase_down_bg_premul = nil;
    id<MTLRenderPipelineState> pso_kawase_down = nil;
    id<MTLRenderPipelineState> pso_kawase_up = nil;
    id<MTLRenderPipelineState> pso_pass3_composite = nil;
    id<MTLRenderPipelineState> pso_nv12_y = nil;
    id<MTLRenderPipelineState> pso_nv12_uv = nil;

    id<MTLBuffer> mesh_vb = nil;
    id<MTLBuffer> mesh_ib = nil;
    id<MTLTexture> dummy_rgba_tex = nil;
    id<MTLTexture> dummy_r8_tex = nil;

    // GPU-only render targets (MTLStorageModePrivate)
    RenderTarget2D rt_skin_down_half{};
    RenderTarget2D rt_skin_lowfreq{};
    RenderTarget2D rt_pass1{};
    RenderTarget2D rt_pass2_color{};
    RenderTarget2D rt_pass2_mask{};
    RenderTarget2D rt_pass2_alt_color{};
    RenderTarget2D rt_pass2_alt_mask{};
    RenderTarget2D rt_mask_ema[2]{};
    uint32_t mask_ema_index = 0;
    bool mask_ema_valid = false;

    RenderTarget2D rt_kawase_down1{};
    RenderTarget2D rt_kawase_down2{};
    RenderTarget2D rt_kawase_down3{};
    RenderTarget2D rt_kawase_up2{};
    RenderTarget2D rt_kawase_up1{};
    RenderTarget2D rt_pass3_rgba{};

    // CPU-uploaded dynamic textures (MTLStorageModeShared)
    DynamicTexture2D tex_lut{};
    DynamicTexture2D tex_semantic_mask{};
    DynamicTexture2D tex_seg_raw{};
    DynamicTexture2D tex_bg_image{};
    DynamicTexture2D cpu_upload_planes[kMaxPoolSlots][3]{};
    uint32_t cpu_upload_ring_cursor = 0;

    // Dual-slot aspect-preserving IOSurface-backed BGRA CVPixelBufferPool for zero-copy async inference
    CVPixelBufferPoolRef async_infer_pool = nullptr;
    uint32_t async_infer_pool_width = 0;
    uint32_t async_infer_pool_height = 0;
    std::shared_ptr<AsyncInferInbox> async_infer_inbox;

    // Bounded 4-slot CVPixelBufferPool
    CVPixelBufferPoolRef output_pool = nullptr;
    uint32_t pool_width = 0;
    uint32_t pool_height = 0;
    OSType pool_pixel_format = 0;
    std::array<OutputPoolSlot, kMaxPoolSlots> output_slots{};

    id<MTLSharedEvent> input_retire_event = nil;
    uint64_t input_retire_seq = 0;

    // Lazy fallback staging buffer (only allocated if ProcessCpuToCpuFallback is called)
    id<MTLTexture> staging_readback_tex = nil;
    uint32_t staging_readback_w = 0;
    uint32_t staging_readback_h = 0;
    std::vector<uint8_t> fallback_cpu_buf;

    bool InitializeInternal(id<MTLDevice> caller_device, std::string* out_error) {
        @autoreleasepool {
            if (caller_device != nil) {
                device = COHAVORA_MTL_RETAIN(caller_device);
            } else {
#if TARGET_OS_IPHONE
                device = MTLCreateSystemDefaultDevice();
#elif TARGET_OS_OSX
                // Prefer default Metal GPU on macOS (Apple Silicon unified or discrete/integrated).
                device = MTLCreateSystemDefaultDevice();
#else
                device = MTLCreateSystemDefaultDevice();
#endif
            }
            if (device == nil) {
                if (out_error) *out_error = "No Metal device available";
                return false;
            }

            command_queue = [device newCommandQueue];
            if (command_queue == nil) {
                if (out_error) *out_error = "Failed to create MTLCommandQueue";
                ShutdownLocked();
                return false;
            }

            CVReturn cv_ret = CVMetalTextureCacheCreate(
                kCFAllocatorDefault, nil, device, nil, &texture_cache);
            if (cv_ret != kCVReturnSuccess || texture_cache == nullptr) {
                if (out_error) *out_error = "CVMetalTextureCacheCreate failed";
                ShutdownLocked();
                return false;
            }

            MTLSamplerDescriptor* samp_desc = [[MTLSamplerDescriptor alloc] init];
            samp_desc.minFilter = MTLSamplerMinFilterLinear;
            samp_desc.magFilter = MTLSamplerMagFilterLinear;
            samp_desc.mipFilter = MTLSamplerMipFilterNotMipmapped;
            samp_desc.sAddressMode = MTLSamplerAddressModeClampToEdge;
            samp_desc.tAddressMode = MTLSamplerAddressModeClampToEdge;
            linear_clamp = [device newSamplerStateWithDescriptor:samp_desc];
            COHAVORA_MTL_RELEASE(samp_desc);
            if (linear_clamp == nil) {
                if (out_error) *out_error = "Failed to create MTLSamplerState";
                ShutdownLocked();
                return false;
            }

            if (!CompilePipelinesLocked(out_error)) {
                ShutdownLocked();
                return false;
            }

            // 1x1 zeroed dummy textures so unbound optional fragment texture slots stay valid.
            {
                static constexpr uint8_t kZeroRgba[4] = {0, 0, 0, 0};
                MTLTextureDescriptor* d_rgba =
                    [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                       width:1
                                                                      height:1
                                                                   mipmapped:NO];
                d_rgba.usage = MTLTextureUsageShaderRead;
                d_rgba.storageMode = MTLStorageModeShared;
                dummy_rgba_tex = [device newTextureWithDescriptor:d_rgba];
                if (dummy_rgba_tex != nil) {
                    [dummy_rgba_tex replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                                      mipmapLevel:0
                                        withBytes:kZeroRgba
                                      bytesPerRow:4];
                }

                MTLTextureDescriptor* d_r8 =
                    [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                       width:1
                                                                      height:1
                                                                   mipmapped:NO];
                d_r8.usage = MTLTextureUsageShaderRead;
                d_r8.storageMode = MTLStorageModeShared;
                dummy_r8_tex = [device newTextureWithDescriptor:d_r8];
                if (dummy_r8_tex != nil) {
                    [dummy_r8_tex replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                                    mipmapLevel:0
                                      withBytes:kZeroRgba
                                    bytesPerRow:1];
                }
                if (dummy_rgba_tex == nil || dummy_r8_tex == nil) {
                    if (out_error) *out_error = "Failed to allocate Metal dummy textures";
                    ShutdownLocked();
                    return false;
                }
            }

            // Static 264-triangle facial reshape mesh vertex/index buffers
            mesh_vb = [device newBufferWithLength:kReshapeMeshVertexCount * sizeof(ReshapeMeshVertex)
                                          options:MTLResourceStorageModeShared];
            const auto& indices = FaceReshapeMeshSolver::TriangleIndices();
            mesh_ib = [device newBufferWithBytes:indices.data()
                                          length:indices.size() * sizeof(uint16_t)
                                         options:MTLResourceStorageModeShared];
            if (mesh_vb == nil || mesh_ib == nil) {
                if (out_error) *out_error = "Failed to allocate Metal reshape mesh buffers";
                ShutdownLocked();
                return false;
            }

            async_infer_inbox = std::make_shared<AsyncInferInbox>();
            input_retire_event = [device newSharedEvent];
            for (auto& s : output_slots) {
                s.ready_event = [device newSharedEvent];
                s.lease_state = std::make_shared<SlotLeaseState>();
            }

            initialized = true;
            diag.initialized = true;
            diag.gpu_nv12_rtv_supported = true;
            return true;
        }
    }

    bool CompilePipelinesLocked(std::string* out_error) {
        NSError* ns_err = nil;
        MTLCompileOptions* opts = [[MTLCompileOptions alloc] init];
        opts.fastMathEnabled = YES;
        NSString* src = [NSString stringWithUTF8String:kMetalEffectMslSource];
        id<MTLLibrary> lib = [device newLibraryWithSource:src options:opts error:&ns_err];
        COHAVORA_MTL_RELEASE(opts);
        if (lib == nil) {
            // Fallback: try default metallib if bundled
            lib = [device newDefaultLibrary];
            if (lib == nil) {
                if (out_error) {
                    *out_error = ns_err ? std::string(ns_err.localizedDescription.UTF8String)
                                        : "Failed to compile Metal effect shaders";
                }
                return false;
            }
        }

        id<MTLFunction> vs_quad = [lib newFunctionWithName:@"vs_fullscreen"];
        id<MTLFunction> vs_mesh = [lib newFunctionWithName:@"vs_mesh_warp"];
        id<MTLFunction> fs_decode_bgra = [lib newFunctionWithName:@"ps_decode_input_bgra"];
        id<MTLFunction> fs_prepass_down = [lib newFunctionWithName:@"ps_prepass_skin_down"];
        id<MTLFunction> fs_prepass_guided = [lib newFunctionWithName:@"ps_prepass_skin_guided"];
        id<MTLFunction> fs_p1 = [lib newFunctionWithName:@"ps_pass1_beauty"];
        id<MTLFunction> fs_p2_color = [lib newFunctionWithName:@"ps_pass2_reshape_color_only"];
        id<MTLFunction> fs_p2_mrt = [lib newFunctionWithName:@"ps_pass2_reshape_mrt"];
        id<MTLFunction> fs_ema = [lib newFunctionWithName:@"ps_mask_temporal_ema"];
        id<MTLFunction> fs_kdown_premul = [lib newFunctionWithName:@"ps_kawase_down_bg_premul"];
        id<MTLFunction> fs_kdown = [lib newFunctionWithName:@"ps_kawase_down"];
        id<MTLFunction> fs_kup = [lib newFunctionWithName:@"ps_kawase_up"];
        id<MTLFunction> fs_p3 = [lib newFunctionWithName:@"ps_pass3_composite"];
        id<MTLFunction> fs_nv12_y = [lib newFunctionWithName:@"ps_rgba_to_nv12_y"];
        id<MTLFunction> fs_nv12_uv = [lib newFunctionWithName:@"ps_rgba_to_nv12_uv"];
        COHAVORA_MTL_RELEASE(lib);

        auto make_pso = [&](id<MTLFunction> vs,
                            id<MTLFunction> fs,
                            MTLVertexDescriptor* vdesc,
                            MTLPixelFormat c0,
                            MTLPixelFormat c1) -> id<MTLRenderPipelineState> {
            if (vs == nil || fs == nil) {
                return nil;
            }
            MTLRenderPipelineDescriptor* pdesc = [[MTLRenderPipelineDescriptor alloc] init];
            pdesc.vertexFunction = vs;
            pdesc.fragmentFunction = fs;
            if (vdesc != nil) {
                pdesc.vertexDescriptor = vdesc;
            }
            pdesc.colorAttachments[0].pixelFormat = c0;
            if (c1 != MTLPixelFormatInvalid) {
                pdesc.colorAttachments[1].pixelFormat = c1;
            }
            NSError* p_err = nil;
            id<MTLRenderPipelineState> pso = [device newRenderPipelineStateWithDescriptor:pdesc error:&p_err];
            COHAVORA_MTL_RELEASE(pdesc);
            if (pso == nil && out_error && out_error->empty() && p_err) {
                *out_error = p_err.localizedDescription.UTF8String;
            }
            return pso;
        };

        MTLVertexDescriptor* mesh_vdesc = [[MTLVertexDescriptor alloc] init];
        mesh_vdesc.attributes[0].format = MTLVertexFormatFloat2;
        mesh_vdesc.attributes[0].offset = offsetof(ReshapeMeshVertex, dst_x);
        mesh_vdesc.attributes[0].bufferIndex = 0;
        mesh_vdesc.attributes[1].format = MTLVertexFormatFloat2;
        mesh_vdesc.attributes[1].offset = offsetof(ReshapeMeshVertex, src_u);
        mesh_vdesc.attributes[1].bufferIndex = 0;
        mesh_vdesc.layouts[0].stride = sizeof(ReshapeMeshVertex);
        mesh_vdesc.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;

        pso_decode_input_bgra = make_pso(vs_quad, fs_decode_bgra, nil, MTLPixelFormatBGRA8Unorm, MTLPixelFormatInvalid);
        pso_prepass_skin_down = make_pso(vs_quad, fs_prepass_down, nil, MTLPixelFormatRGBA8Unorm, MTLPixelFormatInvalid);
        pso_prepass_skin_guided = make_pso(vs_quad, fs_prepass_guided, nil, MTLPixelFormatRGBA8Unorm, MTLPixelFormatInvalid);
        pso_pass1 = make_pso(vs_quad, fs_p1, nil, MTLPixelFormatRGBA8Unorm, MTLPixelFormatInvalid);
        pso_pass2_color_only = make_pso(vs_mesh, fs_p2_color, mesh_vdesc, MTLPixelFormatRGBA8Unorm, MTLPixelFormatInvalid);
        pso_pass2_mrt = make_pso(vs_mesh, fs_p2_mrt, mesh_vdesc, MTLPixelFormatRGBA8Unorm, MTLPixelFormatR8Unorm);
        pso_mask_ema = make_pso(vs_quad, fs_ema, nil, MTLPixelFormatR8Unorm, MTLPixelFormatInvalid);
        pso_kawase_down_bg_premul = make_pso(vs_quad, fs_kdown_premul, nil, MTLPixelFormatRGBA8Unorm, MTLPixelFormatInvalid);
        pso_kawase_down = make_pso(vs_quad, fs_kdown, nil, MTLPixelFormatRGBA8Unorm, MTLPixelFormatInvalid);
        pso_kawase_up = make_pso(vs_quad, fs_kup, nil, MTLPixelFormatRGBA8Unorm, MTLPixelFormatInvalid);
        pso_pass3_composite = make_pso(vs_quad, fs_p3, nil, MTLPixelFormatRGBA8Unorm, MTLPixelFormatInvalid);
        pso_nv12_y = make_pso(vs_quad, fs_nv12_y, nil, MTLPixelFormatR8Unorm, MTLPixelFormatInvalid);
        pso_nv12_uv = make_pso(vs_quad, fs_nv12_uv, nil, MTLPixelFormatRG8Unorm, MTLPixelFormatInvalid);

        COHAVORA_MTL_RELEASE(mesh_vdesc);
        COHAVORA_MTL_RELEASE(vs_quad);
        COHAVORA_MTL_RELEASE(vs_mesh);
        COHAVORA_MTL_RELEASE(fs_decode_bgra);
        COHAVORA_MTL_RELEASE(fs_prepass_down);
        COHAVORA_MTL_RELEASE(fs_prepass_guided);
        COHAVORA_MTL_RELEASE(fs_p1);
        COHAVORA_MTL_RELEASE(fs_p2_color);
        COHAVORA_MTL_RELEASE(fs_p2_mrt);
        COHAVORA_MTL_RELEASE(fs_ema);
        COHAVORA_MTL_RELEASE(fs_kdown_premul);
        COHAVORA_MTL_RELEASE(fs_kdown);
        COHAVORA_MTL_RELEASE(fs_kup);
        COHAVORA_MTL_RELEASE(fs_p3);
        COHAVORA_MTL_RELEASE(fs_nv12_y);
        COHAVORA_MTL_RELEASE(fs_nv12_uv);

        return pso_decode_input_bgra && pso_prepass_skin_down && pso_prepass_skin_guided &&
               pso_pass1 && pso_pass2_color_only && pso_pass2_mrt &&
               pso_mask_ema && pso_kawase_down_bg_premul &&
               pso_kawase_down && pso_kawase_up &&
               pso_pass3_composite && pso_nv12_y && pso_nv12_uv;
    }

    void ShutdownLocked() noexcept {
        initialized = false;
        diag.initialized = false;

        if (async_infer_inbox) {
            std::lock_guard<std::mutex> lk(async_infer_inbox->mutex);
            async_infer_inbox->shutdown = true;
            ++async_infer_inbox->generation;
            if (async_infer_inbox->ready_pb) {
                CVPixelBufferRelease(async_infer_inbox->ready_pb);
                async_infer_inbox->ready_pb = nullptr;
            }
        }
        async_infer_inbox.reset();
        if (async_infer_pool) {
            CVPixelBufferPoolFlush(async_infer_pool, kCVPixelBufferPoolFlushExcessBuffers);
            CVPixelBufferPoolRelease(async_infer_pool);
            async_infer_pool = nullptr;
        }
        async_infer_pool_width = 0;
        async_infer_pool_height = 0;

        if (output_pool) {
            CVPixelBufferPoolFlush(output_pool, kCVPixelBufferPoolFlushExcessBuffers);
            CVPixelBufferPoolRelease(output_pool);
            output_pool = nullptr;
        }
        pool_width = 0;
        pool_height = 0;
        pool_pixel_format = 0;
        for (auto& s : output_slots) {
            s.Reset();
        }
        COHAVORA_MTL_RELEASE(input_retire_event);
        input_retire_seq = 0;

        rt_skin_down_half.Reset();
        rt_skin_lowfreq.Reset();
        rt_pass1.Reset();
        rt_pass2_color.Reset();
        rt_pass2_mask.Reset();
        rt_pass2_alt_color.Reset();
        rt_pass2_alt_mask.Reset();
        rt_mask_ema[0].Reset();
        rt_mask_ema[1].Reset();
        mask_ema_index = 0;
        mask_ema_valid = false;
        rt_kawase_down1.Reset();
        rt_kawase_down2.Reset();
        rt_kawase_down3.Reset();
        rt_kawase_up2.Reset();
        rt_kawase_up1.Reset();
        rt_pass3_rgba.Reset();

        tex_lut.Reset();
        tex_semantic_mask.Reset();
        tex_seg_raw.Reset();
        tex_bg_image.Reset();
        for (auto& ring_slot : cpu_upload_planes) {
            for (auto& t : ring_slot) {
                t.Reset();
            }
        }
        cpu_upload_ring_cursor = 0;

        COHAVORA_MTL_RELEASE(staging_readback_tex);
        staging_readback_w = 0;
        staging_readback_h = 0;
        std::vector<uint8_t>{}.swap(fallback_cpu_buf);

        COHAVORA_MTL_RELEASE(dummy_rgba_tex);
        COHAVORA_MTL_RELEASE(dummy_r8_tex);
        COHAVORA_MTL_RELEASE(mesh_vb);
        COHAVORA_MTL_RELEASE(mesh_ib);
        COHAVORA_MTL_RELEASE(pso_decode_input_bgra);
        COHAVORA_MTL_RELEASE(pso_prepass_skin_down);
        COHAVORA_MTL_RELEASE(pso_prepass_skin_guided);
        COHAVORA_MTL_RELEASE(pso_pass1);
        COHAVORA_MTL_RELEASE(pso_pass2_color_only);
        COHAVORA_MTL_RELEASE(pso_pass2_mrt);
        COHAVORA_MTL_RELEASE(pso_mask_ema);
        COHAVORA_MTL_RELEASE(pso_kawase_down_bg_premul);
        COHAVORA_MTL_RELEASE(pso_kawase_down);
        COHAVORA_MTL_RELEASE(pso_kawase_up);
        COHAVORA_MTL_RELEASE(pso_pass3_composite);
        COHAVORA_MTL_RELEASE(pso_nv12_y);
        COHAVORA_MTL_RELEASE(pso_nv12_uv);
        COHAVORA_MTL_RELEASE(linear_clamp);

        if (texture_cache) {
            CVMetalTextureCacheFlush(texture_cache, 0);
            CFRelease(texture_cache);
            texture_cache = nullptr;
        }
        COHAVORA_MTL_RELEASE(command_queue);
        COHAVORA_MTL_RELEASE(device);
        diag.active_pool_slots = 0;
    }

    bool EnsureRenderTarget(
        RenderTarget2D& rt,
        uint32_t w,
        uint32_t h,
        MTLPixelFormat fmt) noexcept {
        if (rt.texture != nil && rt.width == w && rt.height == h && rt.format == fmt) {
            return true;
        }
        rt.Reset();
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt
                                                                                      width:w
                                                                                     height:h
                                                                                  mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModePrivate;
        rt.texture = [device newTextureWithDescriptor:td];
        if (rt.texture == nil) {
            return false;
        }
        rt.width = w;
        rt.height = h;
        rt.format = fmt;
        return true;
    }

    bool EnsureAndUploadDynamicTexture(
        DynamicTexture2D& dt,
        const uint8_t* data,
        uint32_t w,
        uint32_t h,
        uint32_t stride_bytes,
        uint64_t revision,
        MTLPixelFormat fmt) noexcept {
        if (!data || w == 0 || h == 0) {
            return false;
        }
        if (dt.texture != nil &&
            dt.width == w &&
            dt.height == h &&
            dt.format == fmt &&
            revision != 0 &&
            dt.revision == revision) {
            return true;
        }
        if (dt.texture == nil || dt.width != w || dt.height != h || dt.format != fmt) {
            dt.Reset();
            MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt
                                                                                          width:w
                                                                                         height:h
                                                                                      mipmapped:NO];
            td.usage = MTLTextureUsageShaderRead;
            td.storageMode = MTLStorageModeShared;
            dt.texture = [device newTextureWithDescriptor:td];
            if (dt.texture == nil) {
                return false;
            }
            dt.width = w;
            dt.height = h;
            dt.format = fmt;
        }
        const MTLRegion region = MTLRegionMake2D(0, 0, w, h);
        [dt.texture replaceRegion:region mipmapLevel:0 withBytes:data bytesPerRow:stride_bytes];
        dt.revision = revision;
        return true;
    }

    bool EnsureOutputPoolLocked(uint32_t w, uint32_t h, OSType pixel_format) noexcept {
        if (output_pool && pool_width == w && pool_height == h && pool_pixel_format == pixel_format) {
            return true;
        }
        if (output_pool) {
            CVPixelBufferPoolFlush(output_pool, kCVPixelBufferPoolFlushExcessBuffers);
            CVPixelBufferPoolRelease(output_pool);
            output_pool = nullptr;
        }
        for (auto& s : output_slots) {
            // Detach old lease_state instead of mutating in_use on in-flight prior-resolution frames.
            s.lease_state = std::make_shared<SlotLeaseState>();
        }

        NSDictionary* pool_attrs = @{
            (__bridge NSString*)kCVPixelBufferPoolMinimumBufferCountKey : @(kMaxPoolSlots),
        };
        NSDictionary* pb_attrs = @{
            (__bridge NSString*)kCVPixelBufferPixelFormatTypeKey : @(pixel_format),
            (__bridge NSString*)kCVPixelBufferWidthKey : @(w),
            (__bridge NSString*)kCVPixelBufferHeightKey : @(h),
            (__bridge NSString*)kCVPixelBufferMetalCompatibilityKey : @YES,
#if TARGET_OS_IPHONE
            (__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
#elif TARGET_OS_OSX
            (__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
#endif
        };
        CVReturn rc = CVPixelBufferPoolCreate(
            kCFAllocatorDefault,
            (__bridge CFDictionaryRef)pool_attrs,
            (__bridge CFDictionaryRef)pb_attrs,
            &output_pool);
        if (rc != kCVReturnSuccess || !output_pool) {
            output_pool = nullptr;
            pool_width = 0;
            pool_height = 0;
            pool_pixel_format = 0;
            return false;
        }
        pool_width = w;
        pool_height = h;
        pool_pixel_format = pixel_format;
        diag.active_pool_slots = kMaxPoolSlots;
        return true;
    }

    bool AcquireOutputSlotAndPixelBuffer(
        uint32_t w,
        uint32_t h,
        OSType pixel_format,
        id<MTLCommandBuffer> cmd,
        OutputPoolSlot*& out_slot,
        CVPixelBufferRef& out_pb,
        CVPixelBufferRef& out_deferred_release_pb) noexcept {
        out_slot = nullptr;
        out_pb = nullptr;
        out_deferred_release_pb = nullptr;
        if (!EnsureOutputPoolLocked(w, h, pixel_format)) {
            return false;
        }

        OutputPoolSlot* candidate = nullptr;
        for (auto& s : output_slots) {
            if (!s.lease_state) {
                s.lease_state = std::make_shared<SlotLeaseState>();
            }
            std::lock_guard<std::mutex> lock(s.lease_state->mutex);
            DrainSlotCompletedPendingLocked(*s.lease_state);
            if (s.lease_state->in_use) {
                continue;
            }
            // Wait on any pending consumer retirement MTLSharedEvent on the GPU queue (zero CPU stall).
            if (s.lease_state->discard_buffer && s.ready_event != nil && s.ready_sequence > 0) {
                if (s.ready_event.signaledValue < s.ready_sequence) {
                    [cmd encodeWaitForEvent:s.ready_event value:s.ready_sequence];
                }
                s.lease_state->discard_buffer = false;
            }
            for (auto& r : s.lease_state->readers) {
                if (r.event != nil && r.event.signaledValue < r.value) {
                    [cmd encodeWaitForEvent:r.event value:r.value];
                }
            }
            s.lease_state->in_use = true;
            candidate = &s;
            break;
        }

        if (!candidate) {
            ++diag.pool_exhausted_drops;
            return false;
        }

        NSDictionary* aux = @{
            (__bridge NSString*)kCVPixelBufferPoolAllocationThresholdKey : @(kMaxPoolSlots),
        };
        CVPixelBufferRef pb = nullptr;
        CVReturn rc = CVPixelBufferPoolCreatePixelBufferWithAuxAttributes(
            kCFAllocatorDefault,
            output_pool,
            (__bridge CFDictionaryRef)aux,
            &pb);
        if (rc != kCVReturnSuccess || !pb) {
            std::lock_guard<std::mutex> lock(candidate->lease_state->mutex);
            candidate->lease_state->in_use = false;
            ++diag.pool_exhausted_drops;
            return false;
        }

        {
            std::lock_guard<std::mutex> lock(candidate->lease_state->mutex);
            for (auto& r : candidate->lease_state->readers) {
                r.Reset();
            }
            // Defer CVPixelBufferRelease to [cmd addCompletedHandler:] so the prior IOSurface
            // is only returned to output_pool AFTER GPU wait-for-events and work complete.
            out_deferred_release_pb = candidate->lease_state->pending_release_pb;
            candidate->lease_state->pending_release_pb = nullptr;
        }

        candidate->allocation_id = g_next_allocation_id.fetch_add(1u, std::memory_order_relaxed);
        out_slot = candidate;
        out_pb = pb;
        return true;
    }

    static void EncodeFullscreenDraw(
        id<MTLRenderCommandEncoder> enc,
        id<MTLRenderPipelineState> pso,
        id<MTLSamplerState> sampler) noexcept {
        [enc setRenderPipelineState:pso];
        [enc setFragmentSamplerState:sampler atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }

    bool EnsureAsyncInferPoolLocked(uint32_t target_w, uint32_t target_h) noexcept {
        if (target_w == 0u || target_h == 0u) {
            return false;
        }
        if (async_infer_pool != nullptr &&
            async_infer_pool_width == target_w &&
            async_infer_pool_height == target_h) {
            return true;
        }
        if (async_infer_pool != nullptr) {
            if (async_infer_inbox) {
                std::lock_guard<std::mutex> lk(async_infer_inbox->mutex);
                ++async_infer_inbox->generation;
                if (async_infer_inbox->ready_pb) {
                    CVPixelBufferRelease(async_infer_inbox->ready_pb);
                    async_infer_inbox->ready_pb = nullptr;
                }
            }
            CVPixelBufferPoolFlush(async_infer_pool, kCVPixelBufferPoolFlushExcessBuffers);
            CVPixelBufferPoolRelease(async_infer_pool);
            async_infer_pool = nullptr;
            async_infer_pool_width = 0;
            async_infer_pool_height = 0;
        }
        NSDictionary* pool_attrs = @{
            (__bridge NSString*)kCVPixelBufferPoolMinimumBufferCountKey : @(kAsyncInferPoolSlots),
        };
        NSDictionary* pb_attrs = @{
            (__bridge NSString*)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
            (__bridge NSString*)kCVPixelBufferWidthKey : @(target_w),
            (__bridge NSString*)kCVPixelBufferHeightKey : @(target_h),
            (__bridge NSString*)kCVPixelBufferMetalCompatibilityKey : @YES,
            (__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
        };
        CVReturn rc = CVPixelBufferPoolCreate(
            kCFAllocatorDefault,
            (__bridge CFDictionaryRef)pool_attrs,
            (__bridge CFDictionaryRef)pb_attrs,
            &async_infer_pool);
        if (rc != kCVReturnSuccess || !async_infer_pool) {
            async_infer_pool = nullptr;
            async_infer_pool_width = 0;
            async_infer_pool_height = 0;
            return false;
        }
        async_infer_pool_width = target_w;
        async_infer_pool_height = target_h;
        return true;
    }

    void EncodeAsyncInferenceSampleLocked(
        id<MTLCommandBuffer> cmd,
        id<MTLTexture> in_tex0,
        id<MTLTexture> in_tex1,
        id<MTLTexture> in_tex2,
        const Pass1Uniforms& u1,
        uint32_t dst_w,
        uint32_t dst_h,
        int64_t timestamp_us,
        uint32_t rotation_degrees) noexcept {
        (void)rotation_degrees;
        uint32_t infer_w = kAsyncInferMaxLongEdge;
        uint32_t infer_h = 360u;
        ComputeAspectPreservingInferenceSize(
            dst_w, dst_h, kAsyncInferMaxLongEdge, &infer_w, &infer_h);
        if (pso_decode_input_bgra == nil ||
            !EnsureAsyncInferPoolLocked(infer_w, infer_h) ||
            !async_infer_inbox) {
            return;
        }
        NSDictionary* aux = @{
            (__bridge NSString*)kCVPixelBufferPoolAllocationThresholdKey : @(kAsyncInferPoolSlots),
        };
        CVPixelBufferRef infer_pb = nullptr;
        CVReturn rc = CVPixelBufferPoolCreatePixelBufferWithAuxAttributes(
            kCFAllocatorDefault,
            async_infer_pool,
            (__bridge CFDictionaryRef)aux,
            &infer_pb);
        if (rc == kCVReturnWouldExceedAllocationThreshold) {
            // Reclaim any unconsumed older ready sample so a slot returns to the 2-slot pool.
            {
                std::lock_guard<std::mutex> lk(async_infer_inbox->mutex);
                if (async_infer_inbox->ready_pb) {
                    CVPixelBufferRelease(async_infer_inbox->ready_pb);
                    async_infer_inbox->ready_pb = nullptr;
                }
            }
            rc = CVPixelBufferPoolCreatePixelBufferWithAuxAttributes(
                kCFAllocatorDefault,
                async_infer_pool,
                (__bridge CFDictionaryRef)aux,
                &infer_pb);
        }
        if (rc != kCVReturnSuccess || !infer_pb) {
            return;
        }

        CVMetalTextureRef cv_infer_tex = nullptr;
        CVReturn tex_rc = CVMetalTextureCacheCreateTextureFromImage(
            kCFAllocatorDefault,
            texture_cache,
            infer_pb,
            nil,
            MTLPixelFormatBGRA8Unorm,
            infer_w,
            infer_h,
            0,
            &cv_infer_tex);
        id<MTLTexture> mtl_infer_tex = cv_infer_tex ? CVMetalTextureGetTexture(cv_infer_tex) : nil;
        if (tex_rc != kCVReturnSuccess || mtl_infer_tex == nil) {
            if (cv_infer_tex) CFRelease(cv_infer_tex);
            CVPixelBufferRelease(infer_pb);
            return;
        }

        MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
        rpd.colorAttachments[0].texture = mtl_infer_tex;
        rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

        id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
        [enc setViewport:(MTLViewport){0.0, 0.0, double(infer_w), double(infer_h), 0.0, 1.0}];
        [enc setFragmentBytes:&u1 length:sizeof(u1) atIndex:0];
        [enc setFragmentTexture:(in_tex0 != nil ? in_tex0 : dummy_rgba_tex) atIndex:0];
        [enc setFragmentTexture:(in_tex1 != nil ? in_tex1 : dummy_rgba_tex) atIndex:1];
        [enc setFragmentTexture:(in_tex2 != nil ? in_tex2 : dummy_rgba_tex) atIndex:2];
        EncodeFullscreenDraw(enc, pso_decode_input_bgra, linear_clamp);
        [enc endEncoding];

        CFRelease(cv_infer_tex);

        uint64_t expected_gen = 0;
        {
            std::lock_guard<std::mutex> lk(async_infer_inbox->mutex);
            expected_gen = async_infer_inbox->generation;
        }
        const uint64_t alloc_id = g_next_allocation_id.fetch_add(1u, std::memory_order_relaxed);
        std::shared_ptr<AsyncInferInbox> inbox = async_infer_inbox;
        auto owned_pb = std::make_shared<OwnedCvPixelBuffer>(infer_pb);

        [cmd addCompletedHandler:^(id<MTLCommandBuffer> cb) {
            const bool completed = (cb.status == MTLCommandBufferStatusCompleted);
            std::lock_guard<std::mutex> lk(inbox->mutex);
            if (completed && !inbox->shutdown && inbox->generation == expected_gen) {
                CVPixelBufferRef ready = owned_pb->ReleaseOwnership();
                if (ready) {
                    if (inbox->ready_pb) {
                        CVPixelBufferRelease(inbox->ready_pb);
                    }
                    inbox->ready_pb = ready;
                    inbox->ready_timestamp_us = timestamp_us;
                    inbox->ready_rotation_degrees = 0u;
                    inbox->ready_allocation_id = alloc_id;
                }
            }
        }];
    }

    bool ExecuteThreePassPipeline(
        id<MTLCommandBuffer> cmd,
        id<MTLTexture> in_tex0,
        id<MTLTexture> in_tex1,
        id<MTLTexture> in_tex2,
        uint32_t input_format,
        uint32_t width,
        uint32_t height,
        int64_t timestamp_us,
        uint32_t rotation_degrees,
        const EffectFrameParams& params,
        RenderTarget2D*& out_final_rt,
        std::string* out_error) noexcept {
        out_final_rt = nullptr;

        const uint32_t norm_rot = (rotation_degrees % 360u);
        const bool swap_wh = (norm_rot == 90u || norm_rot == 270u);
        const uint32_t dst_w = swap_wh ? height : width;
        const uint32_t dst_h = swap_wh ? width : height;
        int rot_mode = 0;
        if (norm_rot == 90u) rot_mode = 1;
        else if (norm_rot == 180u) rot_mode = 2;
        else if (norm_rot == 270u) rot_mode = 3;
        width = dst_w;
        height = dst_h;

        if (!EnsureRenderTarget(rt_pass1, width, height, MTLPixelFormatRGBA8Unorm)) {
            if (out_error) *out_error = "Failed to allocate Pass 1 Metal render target";
            return false;
        }

        const auto& beauty = params.config.beauty;
        const bool beauty_on = beauty.enabled;

        bool has_lut = false;
        uint32_t lut_grid = 64u;
        if (beauty_on &&
            beauty.lut_strength > 1e-4f &&
            params.lut_image.rgba_data &&
            params.lut_image.width > 0 &&
            params.lut_image.height > 0 &&
            params.lut_image.stride_bytes >= params.lut_image.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_lut,
                    params.lut_image.rgba_data,
                    params.lut_image.width,
                    params.lut_image.height,
                    params.lut_image.stride_bytes,
                    params.lut_image.revision,
                    MTLPixelFormatRGBA8Unorm)) {
                has_lut = true;
                lut_grid = InferLutGridSize(params.lut_image);
            }
        }

        bool has_semantic_mask = false;
        if (beauty_on &&
            params.semantic_face_mask.rgba_data &&
            params.semantic_face_mask.width > 0 &&
            params.semantic_face_mask.height > 0 &&
            params.semantic_face_mask.stride_bytes >= params.semantic_face_mask.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_semantic_mask,
                    params.semantic_face_mask.rgba_data,
                    params.semantic_face_mask.width,
                    params.semantic_face_mask.height,
                    params.semantic_face_mask.stride_bytes,
                    params.semantic_face_mask.revision,
                    MTLPixelFormatRGBA8Unorm)) {
                has_semantic_mask = true;
            } else {
                if (out_error) *out_error = "Failed to upload Metal semantic mask";
                return false;
            }
        }

        const float clamped_smooth = std::clamp(beauty.smooth, 0.0f, 1.0f);
        const float clamped_under_eye = std::clamp(beauty.under_eye, 0.0f, 1.0f);
        const float clamped_nasolabial = std::clamp(beauty.nasolabial, 0.0f, 1.0f);
        const float clamped_backlight = std::clamp(beauty.backlight, 0.0f, 1.0f);
        const float raw_bl_lift = std::clamp(params.backlight_lift, 0.0f, 1.0f);
        const float under_eye_scale =
            beauty_on ? std::max(clamped_under_eye, clamped_nasolabial) : 0.0f;

        const bool need_lowfreq =
            beauty_on &&
            (clamped_smooth > 1e-4f || beauty.whiten > 1e-4f || beauty.rosiness > 1e-4f ||
             clamped_backlight > 1e-4f || clamped_under_eye > 1e-4f || clamped_nasolabial > 1e-4f);

        Pass1Uniforms u1{};
        FillYuvMatrix(params.color_matrix, params.color_range, u1);
        u1.beauty_params[0] = clamped_smooth;
        u1.beauty_params[1] = std::clamp(beauty.whiten, 0.0f, 1.0f);
        u1.beauty_params[2] = std::clamp(beauty.rosiness, 0.0f, 1.0f);
        u1.beauty_params[3] = std::clamp(beauty.sharpen, 0.0f, 1.0f);
        u1.lut_params[0] = std::clamp(beauty.lut_strength, 0.0f, 1.0f);
        u1.lut_params[1] = static_cast<float>(lut_grid);
        u1.lut_params[2] = has_lut ? 1.0f : 0.0f;
        u1.lut_params[3] = static_cast<float>(input_format);
        u1.frame_size[0] = static_cast<float>(width);
        u1.frame_size[1] = static_cast<float>(height);
        u1.frame_size[2] = 1.0f / static_cast<float>(width);
        u1.frame_size[3] = 1.0f / static_cast<float>(height);
        u1.extra_beauty[0] = beauty_on ? clamped_backlight : 0.0f;
        u1.extra_beauty[1] = under_eye_scale;
        u1.extra_beauty[2] = beauty_on ? std::clamp(beauty.teeth_whiten, 0.0f, 1.0f) : 0.0f;
        u1.extra_beauty[3] = beauty_on ? std::clamp(beauty.eye_brighten, 0.0f, 1.0f) : 0.0f;
        u1.adaptive_params[0] = std::clamp(params.tracking_confidence_fade, 0.0f, 1.0f);
        u1.adaptive_params[1] = raw_bl_lift;
        u1.adaptive_params[2] = std::clamp(params.estimated_noise, 0.0f, 1.0f);
        u1.adaptive_params[3] = 0.0f;
        u1.extra_flags[0] = ComputeFaceAreaScale(params.reshape_mesh);
        u1.extra_flags[1] = static_cast<float>(rot_mode);
        u1.extra_flags[2] = 0.0f;
        u1.extra_flags[3] = 0.0f;

        uint32_t active_faces = 0;
        if (params.reshape_mesh) {
            active_faces = std::min(params.reshape_mesh->active_face_count, kMaxReshapeFaces);
            for (uint32_t f = 0; f < active_faces; ++f) {
                const auto& prot = params.reshape_mesh->faces[f].protection;
                const uint32_t b = f * 6u;
                WriteEllipse(prot.left_eye, u1.ellipses[b + 0], u1.ellipse_trig[b + 0]);
                WriteEllipse(prot.right_eye, u1.ellipses[b + 1], u1.ellipse_trig[b + 1]);
                WriteEllipse(prot.left_brow, u1.ellipses[b + 2], u1.ellipse_trig[b + 2]);
                WriteEllipse(prot.right_brow, u1.ellipses[b + 3], u1.ellipse_trig[b + 3]);
                WriteEllipse(prot.mouth, u1.ellipses[b + 4], u1.ellipse_trig[b + 4]);
                WriteEllipse(prot.nostrils, u1.ellipses[b + 5], u1.ellipse_trig[b + 5]);
            }
        }
        u1.meta_counts[0] = active_faces;
        u1.meta_counts[1] = beauty_on ? 1u : 0u;
        u1.meta_counts[2] = has_semantic_mask ? 1u : 0u;
        u1.meta_counts[3] = 0u;

        // ---------------------------------------------------------------------
        // Optional Dual-Slot Aspect-Preserving IOSurface Zero-Copy Async Inference Sample
        // Encoded on the same MTLCommandBuffer from raw unmodified input planes.
        // ---------------------------------------------------------------------
        if (params.request_async_inference_sample) {
            EncodeAsyncInferenceSampleLocked(
                cmd, in_tex0, in_tex1, in_tex2, u1, width, height, timestamp_us, rotation_degrees);
        }

        // ---------------------------------------------------------------------
        // PrePass (On-Demand): 2-Step W/2 -> W/4 Variance-Guided Low-Freq Skin Base
        // ---------------------------------------------------------------------
        bool has_lowfreq = false;
        if (need_lowfreq) {
            const uint32_t w2 = std::max(1u, width / 2u);
            const uint32_t h2 = std::max(1u, height / 2u);
            const uint32_t lw = std::max(1u, width / 4u);
            const uint32_t lh = std::max(1u, height / 4u);
            if (EnsureRenderTarget(rt_skin_down_half, w2, h2, MTLPixelFormatRGBA8Unorm) &&
                EnsureRenderTarget(rt_skin_lowfreq, lw, lh, MTLPixelFormatRGBA8Unorm)) {
                {
                    MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                    rpd.colorAttachments[0].texture = rt_skin_down_half.texture;
                    rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

                    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                    [enc setViewport:(MTLViewport){0.0, 0.0, double(w2), double(h2), 0.0, 1.0}];
                    [enc setFragmentBytes:&u1 length:sizeof(u1) atIndex:0];
                    [enc setFragmentTexture:(in_tex0 != nil ? in_tex0 : dummy_rgba_tex) atIndex:0];
                    [enc setFragmentTexture:(in_tex1 != nil ? in_tex1 : dummy_rgba_tex) atIndex:1];
                    [enc setFragmentTexture:(in_tex2 != nil ? in_tex2 : dummy_rgba_tex) atIndex:2];
                    EncodeFullscreenDraw(enc, pso_prepass_skin_down, linear_clamp);
                    [enc endEncoding];
                }
                {
                    KawaseUniforms gu{};
                    gu.k_params[0] = 1.0f / static_cast<float>(w2);
                    gu.k_params[1] = 1.0f / static_cast<float>(h2);
                    gu.k_params[2] = 0.008f + 0.022f * clamped_smooth +
                                     0.015f * std::clamp(params.estimated_noise, 0.0f, 1.0f);
                    gu.k_params[3] = 1.75f;

                    MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                    rpd.colorAttachments[0].texture = rt_skin_lowfreq.texture;
                    rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

                    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                    [enc setViewport:(MTLViewport){0.0, 0.0, double(lw), double(lh), 0.0, 1.0}];
                    [enc setFragmentBytes:&gu length:sizeof(gu) atIndex:0];
                    [enc setFragmentTexture:rt_skin_down_half.texture atIndex:0];
                    EncodeFullscreenDraw(enc, pso_prepass_skin_guided, linear_clamp);
                    [enc endEncoding];
                }
                has_lowfreq = true;
            }
        }
        u1.meta_counts[3] = has_lowfreq ? 1u : 0u;

        // ---------------------------------------------------------------------
        // Pass 1: YUV/BGRA/RGBA Decode + Dual-Freq Adaptive Skin Beauty
        //         + Semantic Mask + Backlight + Micro-Beauty + Strict 2D LUT
        // ---------------------------------------------------------------------
        {
            MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
            rpd.colorAttachments[0].texture = rt_pass1.texture;
            rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

            id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
            [enc setViewport:(MTLViewport){0.0, 0.0, double(width), double(height), 0.0, 1.0}];
            [enc setFragmentBytes:&u1 length:sizeof(u1) atIndex:0];
            [enc setFragmentTexture:(in_tex0 != nil ? in_tex0 : dummy_rgba_tex) atIndex:0];
            [enc setFragmentTexture:(in_tex1 != nil ? in_tex1 : dummy_rgba_tex) atIndex:1];
            [enc setFragmentTexture:(in_tex2 != nil ? in_tex2 : dummy_rgba_tex) atIndex:2];
            [enc setFragmentTexture:(has_lut ? tex_lut.texture : dummy_rgba_tex) atIndex:3];
            [enc setFragmentTexture:(has_lowfreq ? rt_skin_lowfreq.texture : dummy_rgba_tex) atIndex:4];
            [enc setFragmentTexture:(has_semantic_mask ? tex_semantic_mask.texture : dummy_rgba_tex) atIndex:5];
            EncodeFullscreenDraw(enc, pso_pass1, linear_clamp);
            [enc endEncoding];
        }

        // ---------------------------------------------------------------------
        // Segmentation Mask Upload & Temporal EMA Stabilization
        // ---------------------------------------------------------------------
        const bool need_bg =
            (params.config.virtual_background.mode == VirtualBackgroundMode::Blur ||
             params.config.virtual_background.mode == VirtualBackgroundMode::Image);
        bool has_mask = false;
        RenderTarget2D* active_mask_rt = nullptr;
        if (need_bg &&
            params.segmentation_mask.data &&
            params.segmentation_mask.width > 0 &&
            params.segmentation_mask.height > 0 &&
            params.segmentation_mask.stride_bytes >= params.segmentation_mask.width) {
            if (EnsureAndUploadDynamicTexture(
                    tex_seg_raw,
                    params.segmentation_mask.data,
                    params.segmentation_mask.width,
                    params.segmentation_mask.height,
                    params.segmentation_mask.stride_bytes,
                    params.segmentation_mask.revision,
                    MTLPixelFormatR8Unorm)) {
                const uint32_t mw = params.segmentation_mask.width;
                const uint32_t mh = params.segmentation_mask.height;
                if (!EnsureRenderTarget(rt_mask_ema[0], mw, mh, MTLPixelFormatR8Unorm) ||
                    !EnsureRenderTarget(rt_mask_ema[1], mw, mh, MTLPixelFormatR8Unorm)) {
                    if (out_error) *out_error = "Failed to allocate Metal EMA mask target";
                    return false;
                }
                const uint32_t curr_idx = mask_ema_index & 1u;
                const uint32_t prev_idx = curr_idx ^ 1u;
                const bool prev_valid =
                    mask_ema_valid &&
                    rt_mask_ema[prev_idx].width == mw &&
                    rt_mask_ema[prev_idx].height == mh;

                KawaseUniforms ku{};
                ku.k_params[0] = 1.0f / static_cast<float>(mw);
                ku.k_params[1] = 1.0f / static_cast<float>(mh);
                ku.k_params[2] = 1.0f;
                ku.k_params[3] = prev_valid ? 1.0f : 0.0f;

                MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = rt_mask_ema[curr_idx].texture;
                rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

                id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                [enc setViewport:(MTLViewport){0.0, 0.0, double(mw), double(mh), 0.0, 1.0}];
                [enc setFragmentBytes:&ku length:sizeof(ku) atIndex:0];
                [enc setFragmentTexture:tex_seg_raw.texture atIndex:0];
                [enc setFragmentTexture:(prev_valid ? rt_mask_ema[prev_idx].texture : dummy_r8_tex) atIndex:1];
                EncodeFullscreenDraw(enc, pso_mask_ema, linear_clamp);
                [enc endEncoding];

                active_mask_rt = &rt_mask_ema[curr_idx];
                mask_ema_index = prev_idx;
                mask_ema_valid = true;
                has_mask = true;
            } else {
                if (out_error) *out_error = "Failed to upload Metal segmentation mask";
                return false;
            }
        } else if (!need_bg) {
            mask_ema_valid = false;
        }

        // ---------------------------------------------------------------------
        // Pass 2: 264-Triangle Facial Reshape Mesh + Radial Eye Enlargement
        // ---------------------------------------------------------------------
        RenderTarget2D* post_pass2_color = &rt_pass1;
        RenderTarget2D* post_pass2_mask = active_mask_rt;

        const bool run_reshape =
            params.config.reshape.enabled &&
            params.reshape_mesh != nullptr &&
            params.reshape_mesh->active_face_count > 0 &&
            params.reshape_mesh->has_any_deformation;

        if (run_reshape) {
            if (!EnsureRenderTarget(rt_pass2_color, width, height, MTLPixelFormatRGBA8Unorm)) {
                if (out_error) *out_error = "Failed to allocate Pass 2 color target";
                return false;
            }
            if (has_mask && !EnsureRenderTarget(rt_pass2_mask, width, height, MTLPixelFormatR8Unorm)) {
                if (out_error) *out_error = "Failed to allocate Pass 2 mask target";
                return false;
            }

            const uint32_t active_faces =
                std::min(params.reshape_mesh->active_face_count, kMaxReshapeFaces);

            auto draw_face_mesh = [&](const SolvedFaceMesh& face,
                                      uint32_t index_count,
                                      id<MTLTexture> src_color,
                                      id<MTLTexture> src_mask) {
                Pass2Uniforms u2{};
                u2.eye_warps[0][0] = face.left_eye.center_x;
                u2.eye_warps[0][1] = face.left_eye.center_y;
                u2.eye_warps[0][2] = face.left_eye.radius;
                u2.eye_warps[0][3] = face.left_eye.strength;
                u2.eye_warps[1][0] = face.right_eye.center_x;
                u2.eye_warps[1][1] = face.right_eye.center_y;
                u2.eye_warps[1][2] = face.right_eye.radius;
                u2.eye_warps[1][3] = face.right_eye.strength;
                u2.frame_info[0] = static_cast<float>(height) / static_cast<float>(width);
                u2.frame_info[1] = has_mask ? 1.0f : 0.0f;

                // The second mesh touches only the inner rings. Preserve the
                // first pass outside that region in both color and mask.
                const auto load = index_count == kReshapeMeshIndexCount ? MTLLoadActionDontCare : MTLLoadActionLoad;
                MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = rt_pass2_color.texture;
                rpd.colorAttachments[0].loadAction = load;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                if (has_mask) {
                    rpd.colorAttachments[1].texture = rt_pass2_mask.texture;
                    rpd.colorAttachments[1].loadAction = load;
                    rpd.colorAttachments[1].storeAction = MTLStoreActionStore;
                }

                id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                [enc setViewport:(MTLViewport){0.0, 0.0, double(width), double(height), 0.0, 1.0}];
                [enc setRenderPipelineState:(has_mask ? pso_pass2_mrt : pso_pass2_color_only)];
                // 145 * 16 = 2320 bytes <= 4096-byte setVertexBytes limit: immune to 2-face / multi-frame overwrite.
                [enc setVertexBytes:face.vertices.data()
                             length:kReshapeMeshVertexCount * sizeof(ReshapeMeshVertex)
                            atIndex:0];
                [enc setFragmentBytes:&u2 length:sizeof(u2) atIndex:0];
                [enc setFragmentTexture:src_color atIndex:0];
                if (has_mask) {
                    [enc setFragmentTexture:src_mask atIndex:1];
                }
                [enc setFragmentSamplerState:linear_clamp atIndex:0];
                [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:index_count
                                 indexType:MTLIndexTypeUInt16
                               indexBuffer:mesh_ib
                         indexBufferOffset:0];
                [enc endEncoding];
            };

            draw_face_mesh(
                params.reshape_mesh->faces[0],
                kReshapeMeshIndexCount,
                rt_pass1.texture,
                has_mask ? active_mask_rt->texture : nil);

            if (active_faces > 1u && params.reshape_mesh->faces[1].has_deformation) {
                if (!EnsureRenderTarget(rt_pass2_alt_color, width, height, MTLPixelFormatRGBA8Unorm)) {
                    if (out_error) *out_error = "Failed to allocate Pass 2 alt color target";
                    return false;
                }
                id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
                [blit copyFromTexture:rt_pass2_color.texture
                          sourceSlice:0
                          sourceLevel:0
                         sourceOrigin:MTLOriginMake(0, 0, 0)
                           sourceSize:MTLSizeMake(width, height, 1)
                            toTexture:rt_pass2_alt_color.texture
                     destinationSlice:0
                     destinationLevel:0
                    destinationOrigin:MTLOriginMake(0, 0, 0)];
                if (has_mask) {
                    if (!EnsureRenderTarget(rt_pass2_alt_mask, width, height, MTLPixelFormatR8Unorm)) {
                        [blit endEncoding];
                        if (out_error) *out_error = "Failed to allocate Pass 2 alt mask target";
                        return false;
                    }
                    [blit copyFromTexture:rt_pass2_mask.texture
                              sourceSlice:0
                              sourceLevel:0
                             sourceOrigin:MTLOriginMake(0, 0, 0)
                               sourceSize:MTLSizeMake(width, height, 1)
                                toTexture:rt_pass2_alt_mask.texture
                         destinationSlice:0
                         destinationLevel:0
                        destinationOrigin:MTLOriginMake(0, 0, 0)];
                }
                [blit endEncoding];

                constexpr uint32_t kInnerRingsIndexCount =
                    (kReshapeMeshSectors + kReshapeMeshSectors * 2u * 4u) * 3u;
                draw_face_mesh(
                    params.reshape_mesh->faces[1],
                    kInnerRingsIndexCount,
                    rt_pass2_alt_color.texture,
                    has_mask ? rt_pass2_alt_mask.texture : nil);
            }

            post_pass2_color = &rt_pass2_color;
            if (has_mask) {
                post_pass2_mask = &rt_pass2_mask;
            }
        }

        // ---------------------------------------------------------------------
        // Pass 3: Foreground-Stripped Dual-Kawase Blur + Guided Bilateral Mask
        //         + Virtual Background Compositing & Fail-Closed Privacy Shield
        // ---------------------------------------------------------------------
        const auto bg_mode = params.config.virtual_background.mode;
        const bool vb_enabled =
            (bg_mode == VirtualBackgroundMode::Blur || bg_mode == VirtualBackgroundMode::Image);
        const bool privacy_shield = params.virtual_bg_privacy_shield && !has_mask;
        if (!vb_enabled && !privacy_shield) {
            out_final_rt = post_pass2_color;
            return true;
        }

        bool has_bg_image = false;
        if (bg_mode == VirtualBackgroundMode::Image &&
            params.background_image.rgba_data &&
            params.background_image.width > 0 &&
            params.background_image.height > 0 &&
            params.background_image.stride_bytes >= params.background_image.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_bg_image,
                    params.background_image.rgba_data,
                    params.background_image.width,
                    params.background_image.height,
                    params.background_image.stride_bytes,
                    params.background_image.revision,
                    MTLPixelFormatRGBA8Unorm)) {
                has_bg_image = true;
            }
        }

        const VirtualBackgroundMode eff_bg_mode =
            (bg_mode == VirtualBackgroundMode::Image && has_bg_image)
                ? VirtualBackgroundMode::Image
                : VirtualBackgroundMode::Blur;
        const bool need_kawase = (eff_bg_mode == VirtualBackgroundMode::Blur) || !has_bg_image;
        if (need_kawase) {
            const uint32_t w2 = std::max(1u, width / 2u);
            const uint32_t h2 = std::max(1u, height / 2u);
            const uint32_t w4 = std::max(1u, width / 4u);
            const uint32_t h4 = std::max(1u, height / 4u);
            const uint32_t w8 = std::max(1u, width / 8u);
            const uint32_t h8 = std::max(1u, height / 8u);

            if (!EnsureRenderTarget(rt_kawase_down1, w2, h2, MTLPixelFormatRGBA8Unorm) ||
                !EnsureRenderTarget(rt_kawase_down2, w4, h4, MTLPixelFormatRGBA8Unorm) ||
                !EnsureRenderTarget(rt_kawase_down3, w8, h8, MTLPixelFormatRGBA8Unorm) ||
                !EnsureRenderTarget(rt_kawase_up2, w4, h4, MTLPixelFormatRGBA8Unorm) ||
                !EnsureRenderTarget(rt_kawase_up1, w2, h2, MTLPixelFormatRGBA8Unorm)) {
                if (out_error) *out_error = "Failed to allocate Metal Kawase pyramid targets";
                return false;
            }

            const float blur_strength_eff =
                privacy_shield ? 1.0f : std::clamp(params.config.virtual_background.blur_strength, 0.0f, 1.0f);
            const float blur_scale = 0.75f + 1.50f * blur_strength_eff;

            // Level 0: Foreground-stripped premultiplied downsample (rgb*(1-m), 1-m)
            {
                KawaseUniforms ku{};
                ku.k_params[0] = 1.0f / static_cast<float>(rt_kawase_down1.width);
                ku.k_params[1] = 1.0f / static_cast<float>(rt_kawase_down1.height);
                ku.k_params[2] = blur_scale;
                ku.k_params[3] = (has_mask && post_pass2_mask != nullptr) ? 1.0f : 0.0f;

                MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = rt_kawase_down1.texture;
                rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

                id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                [enc setViewport:(MTLViewport){0.0, 0.0, double(rt_kawase_down1.width), double(rt_kawase_down1.height), 0.0, 1.0}];
                [enc setFragmentBytes:&ku length:sizeof(ku) atIndex:0];
                [enc setFragmentTexture:post_pass2_color->texture atIndex:0];
                [enc setFragmentTexture:((has_mask && post_pass2_mask) ? post_pass2_mask->texture : dummy_r8_tex) atIndex:1];
                EncodeFullscreenDraw(enc, pso_kawase_down_bg_premul, linear_clamp);
                [enc endEncoding];
            }

            auto run_kawase = [&](id<MTLRenderPipelineState> pso,
                                  id<MTLTexture> src_tex,
                                  const RenderTarget2D& dst_rt) {
                KawaseUniforms ku{};
                ku.k_params[0] = 1.0f / static_cast<float>(dst_rt.width);
                ku.k_params[1] = 1.0f / static_cast<float>(dst_rt.height);
                ku.k_params[2] = blur_scale;

                MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = dst_rt.texture;
                rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

                id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                [enc setViewport:(MTLViewport){0.0, 0.0, double(dst_rt.width), double(dst_rt.height), 0.0, 1.0}];
                [enc setFragmentBytes:&ku length:sizeof(ku) atIndex:0];
                [enc setFragmentTexture:src_tex atIndex:0];
                EncodeFullscreenDraw(enc, pso, linear_clamp);
                [enc endEncoding];
            };

            run_kawase(pso_kawase_down, rt_kawase_down1.texture, rt_kawase_down2);
            run_kawase(pso_kawase_down, rt_kawase_down2.texture, rt_kawase_down3);
            run_kawase(pso_kawase_up, rt_kawase_down3.texture, rt_kawase_up2);
            run_kawase(pso_kawase_up, rt_kawase_up2.texture, rt_kawase_up1);
        }

        if (!EnsureRenderTarget(rt_pass3_rgba, width, height, MTLPixelFormatRGBA8Unorm)) {
            if (out_error) *out_error = "Failed to allocate Pass 3 composite target";
            return false;
        }

        Pass3Uniforms u3{};
        u3.bg_params[0] = static_cast<float>(static_cast<int32_t>(eff_bg_mode));
        u3.bg_params[1] =
            privacy_shield ? 1.0f : std::clamp(params.config.virtual_background.blur_strength, 0.0f, 1.0f);
        u3.bg_params[2] = std::clamp(params.config.virtual_background.edge_feather, 0.0f, 1.0f);
        u3.bg_params[3] = has_mask ? 1.0f : 0.0f;
        u3.tex_info[0] = static_cast<float>(width);
        u3.tex_info[1] = static_cast<float>(height);
        u3.tex_info[2] = static_cast<float>(post_pass2_mask ? post_pass2_mask->width : width);
        u3.tex_info[3] = static_cast<float>(post_pass2_mask ? post_pass2_mask->height : height);
        u3.bg_uv_xform[0] = 1.0f;
        u3.bg_uv_xform[1] = 1.0f;
        u3.bg_uv_xform[2] = 0.0f;
        u3.bg_uv_xform[3] = 0.0f;
        if (has_bg_image) {
            const float frame_ar = static_cast<float>(width) / static_cast<float>(height);
            const float bg_ar = static_cast<float>(tex_bg_image.width) / static_cast<float>(tex_bg_image.height);
            if (bg_ar > frame_ar) {
                const float sx = frame_ar / bg_ar;
                u3.bg_uv_xform[0] = sx;
                u3.bg_uv_xform[2] = 0.5f * (1.0f - sx);
            } else if (bg_ar < frame_ar) {
                const float sy = bg_ar / frame_ar;
                u3.bg_uv_xform[1] = sy;
                u3.bg_uv_xform[3] = 0.5f * (1.0f - sy);
            }
        }
        u3.flags[0] = has_bg_image ? 1.0f : 0.0f;
        u3.flags[1] = privacy_shield ? 1.0f : 0.0f;

        MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
        rpd.colorAttachments[0].texture = rt_pass3_rgba.texture;
        rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

        id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
        [enc setViewport:(MTLViewport){0.0, 0.0, double(width), double(height), 0.0, 1.0}];
        [enc setFragmentBytes:&u3 length:sizeof(u3) atIndex:0];
        [enc setFragmentTexture:post_pass2_color->texture atIndex:0];
        [enc setFragmentTexture:((has_mask && post_pass2_mask) ? post_pass2_mask->texture : dummy_r8_tex) atIndex:1];
        [enc setFragmentTexture:(need_kawase ? rt_kawase_up1.texture : dummy_rgba_tex) atIndex:2];
        [enc setFragmentTexture:(has_bg_image ? tex_bg_image.texture : dummy_rgba_tex) atIndex:3];
        EncodeFullscreenDraw(enc, pso_pass3_composite, linear_clamp);
        [enc endEncoding];

        out_final_rt = &rt_pass3_rgba;
        return true;
    }

    bool EncodeFinalRgbaToPooledNv12(
        id<MTLCommandBuffer> cmd,
        const RenderTarget2D& final_rgba,
        uint32_t color_matrix,
        uint32_t color_range,
        uint32_t rotation_degrees,
        int64_t timestamp_us,
        lk_native_frame_path output_path,
        lk_native_frame_descriptor* out_frame,
        std::string* out_error) noexcept {
        const uint32_t out_w = final_rgba.width & ~1u;
        const uint32_t out_h = final_rgba.height & ~1u;
        if (out_w < 2u || out_h < 2u) {
            if (out_error) *out_error = "Output NV12 dimensions must be >= 2x2";
            return false;
        }
        const OSType pb_fmt = (color_range == 2u)
                                  ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
                                  : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;

        OutputPoolSlot* slot = nullptr;
        CVPixelBufferRef out_pb = nullptr;
        CVPixelBufferRef deferred_release_pb = nullptr;
        if (!AcquireOutputSlotAndPixelBuffer(
                out_w, out_h, pb_fmt, cmd, slot, out_pb, deferred_release_pb)) {
            if (out_error) *out_error = "Metal CVPixelBuffer pool exhausted (all 4 slots retained)";
            return false;
        }

        CVMetalTextureRef cv_y_tex = nullptr;
        CVMetalTextureRef cv_uv_tex = nullptr;
        CVReturn rc_y = CVMetalTextureCacheCreateTextureFromImage(
            kCFAllocatorDefault, texture_cache, out_pb, nil,
            MTLPixelFormatR8Unorm, out_w, out_h, 0, &cv_y_tex);
        CVReturn rc_uv = CVMetalTextureCacheCreateTextureFromImage(
            kCFAllocatorDefault, texture_cache, out_pb, nil,
            MTLPixelFormatRG8Unorm, out_w / 2u, out_h / 2u, 1, &cv_uv_tex);
        id<MTLTexture> mtl_y = cv_y_tex ? CVMetalTextureGetTexture(cv_y_tex) : nil;
        id<MTLTexture> mtl_uv = cv_uv_tex ? CVMetalTextureGetTexture(cv_uv_tex) : nil;

        if (rc_y != kCVReturnSuccess || rc_uv != kCVReturnSuccess || mtl_y == nil || mtl_uv == nil) {
            if (cv_y_tex) CFRelease(cv_y_tex);
            if (cv_uv_tex) CFRelease(cv_uv_tex);
            CVPixelBufferRelease(out_pb);
            std::lock_guard<std::mutex> lock(slot->lease_state->mutex);
            if (deferred_release_pb) {
                if (slot->lease_state->pending_release_pb) {
                    CVPixelBufferRelease(slot->lease_state->pending_release_pb);
                }
                slot->lease_state->pending_release_pb = deferred_release_pb;
            }
            slot->lease_state->in_use = false;
            if (out_error) *out_error = "Failed to bind CVPixelBuffer NV12 planes to Metal textures";
            return false;
        }

        Nv12Uniforms nu{};
        nu.nv12_params[0] = 1.0f / static_cast<float>(out_w);
        nu.nv12_params[1] = 1.0f / static_cast<float>(out_h);
        nu.nv12_params[2] = static_cast<float>(color_matrix == 0 ? 1u : color_matrix);
        nu.nv12_params[3] = (color_range == 2u) ? 1.0f : 0.0f;

        {
            MTLRenderPassDescriptor* rpd_y = [MTLRenderPassDescriptor renderPassDescriptor];
            rpd_y.colorAttachments[0].texture = mtl_y;
            rpd_y.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            rpd_y.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> enc_y = [cmd renderCommandEncoderWithDescriptor:rpd_y];
            [enc_y setViewport:(MTLViewport){0.0, 0.0, double(out_w), double(out_h), 0.0, 1.0}];
            [enc_y setFragmentBytes:&nu length:sizeof(nu) atIndex:0];
            [enc_y setFragmentTexture:final_rgba.texture atIndex:0];
            EncodeFullscreenDraw(enc_y, pso_nv12_y, linear_clamp);
            [enc_y endEncoding];
        }
        {
            MTLRenderPassDescriptor* rpd_uv = [MTLRenderPassDescriptor renderPassDescriptor];
            rpd_uv.colorAttachments[0].texture = mtl_uv;
            rpd_uv.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            rpd_uv.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> enc_uv = [cmd renderCommandEncoderWithDescriptor:rpd_uv];
            [enc_uv setViewport:(MTLViewport){0.0, 0.0, double(out_w / 2u), double(out_h / 2u), 0.0, 1.0}];
            [enc_uv setFragmentBytes:&nu length:sizeof(nu) atIndex:0];
            [enc_uv setFragmentTexture:final_rgba.texture atIndex:0];
            EncodeFullscreenDraw(enc_uv, pso_nv12_uv, linear_clamp);
            [enc_uv endEncoding];
        }

        const uint64_t ready_seq = ++slot->ready_sequence;
        if (slot->ready_event != nil) {
            [cmd encodeSignalEvent:slot->ready_event value:ready_seq];
        }
        if (input_retire_event != nil) {
            const uint64_t retire_seq = ++input_retire_seq;
            [cmd encodeSignalEvent:input_retire_event value:retire_seq];
        }

        if (deferred_release_pb != nullptr) {
            CVPixelBufferRef pb_to_drop = deferred_release_pb;
            deferred_release_pb = nullptr;
            [cmd addCompletedHandler:^(id<MTLCommandBuffer>) {
                CVPixelBufferRelease(pb_to_drop);
            }];
        }

        [cmd commit];
        CFRelease(cv_y_tex);
        CFRelease(cv_uv_tex);
        CVMetalTextureCacheFlush(texture_cache, 0);

        auto* proxy = new SlotReleaseProxy();
        proxy->state = slot->lease_state;
        proxy->pixel_buffer = out_pb;
        proxy->ready_event = (slot->ready_event != nil) ? COHAVORA_MTL_RETAIN(slot->ready_event) : nil;
        proxy->refcount.store(1u, std::memory_order_relaxed);

        lk_native_frame_descriptor desc{};
        desc.struct_size = sizeof(desc);
        desc.frame_kind = LK_NATIVE_FRAME_METAL_CVPIXELBUFFER;
        desc.path = static_cast<uint32_t>(output_path);
        desc.width = out_w;
        desc.height = out_h;
        desc.rotation_degrees = rotation_degrees;
        desc.color_matrix = color_matrix;
        desc.color_range = color_range;
        desc.timestamp_us = timestamp_us;
        desc.allocation_id = slot->allocation_id;
        desc.native_handle = reinterpret_cast<uintptr_t>(out_pb);
        desc.ready_sync.struct_size = sizeof(desc.ready_sync);
        desc.ready_sync.sync_kind =
            slot->ready_event ? LK_NATIVE_SYNC_METAL_SHARED_EVENT : LK_NATIVE_SYNC_NONE;
        desc.ready_sync.handle =
            slot->ready_event ? reinterpret_cast<uintptr_t>((__bridge void*)slot->ready_event) : 0;
        desc.ready_sync.value = ready_seq;
        desc.ready_sync.fd = -1;
        desc.release_fn = &ReleasePooledFrameCallback;
        desc.release_owner = proxy;

        *out_frame = desc;
        return true;
    }

    bool UploadCpuFrameToTextures(
        const cohavora_video_cpu_frame_v1& in_frame,
        id<MTLTexture>& out_t0,
        id<MTLTexture>& out_t1,
        id<MTLTexture>& out_t2,
        uint32_t& out_fmt_code,
        std::string* out_error) noexcept {
        out_t0 = nil;
        out_t1 = nil;
        out_t2 = nil;
        if (in_frame.width < 2u || in_frame.height < 2u) {
            if (out_error) *out_error = "Invalid CPU frame dimensions";
            return false;
        }
        auto& upload_planes = cpu_upload_planes[cpu_upload_ring_cursor++ % kMaxPoolSlots];
        const uint32_t cap = in_frame.format_cap;
        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
            if (in_frame.plane_count < 1 || !in_frame.planes[0].data ||
                in_frame.planes[0].stride_bytes < in_frame.width * 4u) {
                if (out_error) *out_error = "Invalid CPU RGBA plane";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    upload_planes[0],
                    in_frame.planes[0].data,
                    in_frame.width,
                    in_frame.height,
                    in_frame.planes[0].stride_bytes,
                    0,
                    MTLPixelFormatRGBA8Unorm)) {
                return false;
            }
            out_t0 = upload_planes[0].texture;
            out_fmt_code = 0u;
            return true;
        }
        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
            const uint32_t cw = (in_frame.width + 1u) / 2u;
            const uint32_t ch = (in_frame.height + 1u) / 2u;
            if (in_frame.plane_count < 2 ||
                !in_frame.planes[0].data || !in_frame.planes[1].data ||
                in_frame.planes[0].stride_bytes < in_frame.width ||
                in_frame.planes[1].stride_bytes < cw * 2u) {
                if (out_error) *out_error = "Invalid CPU NV12 planes";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    upload_planes[0],
                    in_frame.planes[0].data,
                    in_frame.width,
                    in_frame.height,
                    in_frame.planes[0].stride_bytes,
                    0,
                    MTLPixelFormatR8Unorm) ||
                !EnsureAndUploadDynamicTexture(
                    upload_planes[1],
                    in_frame.planes[1].data,
                    cw,
                    ch,
                    in_frame.planes[1].stride_bytes,
                    0,
                    MTLPixelFormatRG8Unorm)) {
                return false;
            }
            out_t0 = upload_planes[0].texture;
            out_t1 = upload_planes[1].texture;
            out_fmt_code = 1u;
            return true;
        }
        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
            const uint32_t cw = (in_frame.width + 1u) / 2u;
            const uint32_t ch = (in_frame.height + 1u) / 2u;
            if (in_frame.plane_count < 3 ||
                !in_frame.planes[0].data || !in_frame.planes[1].data || !in_frame.planes[2].data ||
                in_frame.planes[0].stride_bytes < in_frame.width ||
                in_frame.planes[1].stride_bytes < cw ||
                in_frame.planes[2].stride_bytes < cw) {
                if (out_error) *out_error = "Invalid CPU I420 planes";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    upload_planes[0],
                    in_frame.planes[0].data,
                    in_frame.width,
                    in_frame.height,
                    in_frame.planes[0].stride_bytes,
                    0,
                    MTLPixelFormatR8Unorm) ||
                !EnsureAndUploadDynamicTexture(
                    upload_planes[1],
                    in_frame.planes[1].data,
                    cw,
                    ch,
                    in_frame.planes[1].stride_bytes,
                    0,
                    MTLPixelFormatR8Unorm) ||
                !EnsureAndUploadDynamicTexture(
                    upload_planes[2],
                    in_frame.planes[2].data,
                    cw,
                    ch,
                    in_frame.planes[2].stride_bytes,
                    0,
                    MTLPixelFormatR8Unorm)) {
                return false;
            }
            out_t0 = upload_planes[0].texture;
            out_t1 = upload_planes[1].texture;
            out_t2 = upload_planes[2].texture;
            out_fmt_code = 2u;
            return true;
        }
        if (out_error) *out_error = "Unsupported CPU pixel format";
        return false;
    }
};

MetalEffectRenderer::MetalEffectRenderer() : impl_(std::make_unique<Impl>()) {}
MetalEffectRenderer::~MetalEffectRenderer() { Shutdown(); }

bool MetalEffectRenderer::Initialize(std::string* out_error) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
    return impl_->InitializeInternal(nil, out_error);
}

bool MetalEffectRenderer::InitializeWithDevice(void* mtl_device, std::string* out_error) {
    if (!mtl_device) {
        if (out_error) *out_error = "Null id<MTLDevice> pointer";
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
    id<MTLDevice> dev = (__bridge id<MTLDevice>)mtl_device;
    return impl_->InitializeInternal(dev, out_error);
}

void MetalEffectRenderer::Shutdown() noexcept {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
}

void MetalEffectRenderer::ReleaseResources() noexcept {
    Shutdown();
}

bool MetalEffectRenderer::IsInitialized() const noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->initialized;
}

void MetalEffectRenderer::ReleaseFallbackBuffers() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    COHAVORA_MTL_RELEASE(impl_->staging_readback_tex);
    impl_->staging_readback_w = 0;
    impl_->staging_readback_h = 0;
    std::vector<uint8_t>{}.swap(impl_->fallback_cpu_buf);
}

void MetalEffectRenderer::ResetTemporalState() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->mask_ema_valid = false;
    impl_->mask_ema_index = 0;
    impl_->tex_semantic_mask.revision = 0;
    if (impl_->async_infer_inbox) {
        std::lock_guard<std::mutex> lk(impl_->async_infer_inbox->mutex);
        ++impl_->async_infer_inbox->generation;
        if (impl_->async_infer_inbox->ready_pb) {
            CVPixelBufferRelease(impl_->async_infer_inbox->ready_pb);
            impl_->async_infer_inbox->ready_pb = nullptr;
        }
    }
}

bool MetalEffectRenderer::AcquireAsyncInferenceNativeFrame(
    lk_native_frame_descriptor* out_lowres_native) {
    if (!out_lowres_native || !impl_) {
        return false;
    }
    std::shared_ptr<AsyncInferInbox> inbox;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        inbox = impl_->async_infer_inbox;
    }
    if (!inbox) {
        return false;
    }

    CVPixelBufferRef pb = nullptr;
    int64_t ts_us = 0;
    uint32_t rot_deg = 0;
    uint64_t alloc_id = 0;
    {
        std::lock_guard<std::mutex> lk(inbox->mutex);
        if (!inbox->ready_pb) {
            return false;
        }
        // CFRetain for caller ownership, then drop the inbox's reference.
        pb = inbox->ready_pb;
        CFRetain(pb);
        CVPixelBufferRelease(inbox->ready_pb);
        inbox->ready_pb = nullptr;
        ts_us = inbox->ready_timestamp_us;
        rot_deg = inbox->ready_rotation_degrees;
        alloc_id = inbox->ready_allocation_id;
    }

    lk_native_frame_descriptor desc{};
    desc.struct_size = sizeof(desc);
    desc.frame_kind = LK_NATIVE_FRAME_METAL_CVPIXELBUFFER;
    desc.path = LK_NATIVE_PATH_LOCAL_PREVIEW;
    desc.width = static_cast<uint32_t>(CVPixelBufferGetWidth(pb));
    desc.height = static_cast<uint32_t>(CVPixelBufferGetHeight(pb));
    desc.rotation_degrees = rot_deg;
    desc.color_matrix = 1u;
    desc.color_range = 2u; // Full-range 32BGRA
    desc.timestamp_us = ts_us;
    desc.allocation_id = alloc_id;
    desc.native_handle = reinterpret_cast<uintptr_t>(pb);
    desc.ready_sync.struct_size = sizeof(desc.ready_sync);
    desc.ready_sync.sync_kind = LK_NATIVE_SYNC_NONE;
    desc.ready_sync.fd = -1;
    desc.release_fn = &ReleaseAsyncInferPixelBufferCallback;
    desc.release_owner = pb;

    *out_lowres_native = desc;
    return true;
}

bool MetalEffectRenderer::GetLastInputRetirementToken(lk_native_sync_token* out_token) const noexcept {
    if (!out_token) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized || impl_->input_retire_event == nil || impl_->input_retire_seq == 0) {
        return false;
    }
    *out_token = lk_native_sync_token{};
    out_token->struct_size = sizeof(lk_native_sync_token);
    out_token->sync_kind = LK_NATIVE_SYNC_METAL_SHARED_EVENT;
    out_token->handle = reinterpret_cast<uintptr_t>((__bridge void*)impl_->input_retire_event);
    out_token->value = impl_->input_retire_seq;
    out_token->fd = -1;
    return true;
}

EffectRenderDiagnostics MetalEffectRenderer::GetDiagnostics() const noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->diag;
}

bool MetalEffectRenderer::ProcessNativeFrame(
    const lk_native_frame_descriptor& in_frame,
    const VideoEffectRenderInput& input,
    lk_native_frame_descriptor* out_frame,
    std::string* out_error) {
    return ProcessNativeFrame(in_frame, ConvertRenderInputToFrameParams(input), out_frame, out_error);
}

bool MetalEffectRenderer::ProcessNativeFrame(
    const lk_native_frame_descriptor& in_frame,
    const EffectFrameParams& params,
    lk_native_frame_descriptor* out_frame,
    std::string* out_error) {
    if (!out_frame) {
        if (out_error) *out_error = "Null out_frame";
        return false;
    }
    if (in_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        in_frame.frame_kind != LK_NATIVE_FRAME_METAL_CVPIXELBUFFER ||
        in_frame.native_handle == 0 ||
        in_frame.width < 2u || in_frame.height < 2u) {
        if (out_error) *out_error = "Invalid METAL_CVPIXELBUFFER input descriptor";
        return false;
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized && !impl_->InitializeInternal(nil, out_error)) {
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    @autoreleasepool {
        CVPixelBufferRef in_pb = reinterpret_cast<CVPixelBufferRef>(in_frame.native_handle);
        const OSType pix_fmt = CVPixelBufferGetPixelFormatType(in_pb);
        const uint32_t width = static_cast<uint32_t>(CVPixelBufferGetWidth(in_pb));
        const uint32_t height = static_cast<uint32_t>(CVPixelBufferGetHeight(in_pb));
        if (width < 2u || height < 2u) {
            if (out_error) *out_error = "Invalid CVPixelBuffer dimensions";
            return false;
        }

        CVMetalTextureRef cv_in0 = nullptr;
        CVMetalTextureRef cv_in1 = nullptr;
        uint32_t input_fmt_code = 0;
        uint32_t eff_range = (in_frame.color_range != 0) ? in_frame.color_range : params.color_range;

        if (pix_fmt == kCVPixelFormatType_32BGRA) {
            if (CVMetalTextureCacheCreateTextureFromImage(
                    kCFAllocatorDefault, impl_->texture_cache, in_pb, nil,
                    MTLPixelFormatBGRA8Unorm, width, height, 0, &cv_in0) != kCVReturnSuccess) {
                if (out_error) *out_error = "Failed to bind BGRA CVPixelBuffer to Metal";
                return false;
            }
            input_fmt_code = 0u;
        } else if (pix_fmt == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ||
                   pix_fmt == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) {
            if (CVMetalTextureCacheCreateTextureFromImage(
                    kCFAllocatorDefault, impl_->texture_cache, in_pb, nil,
                    MTLPixelFormatR8Unorm, width, height, 0, &cv_in0) != kCVReturnSuccess ||
                CVMetalTextureCacheCreateTextureFromImage(
                    kCFAllocatorDefault, impl_->texture_cache, in_pb, nil,
                    MTLPixelFormatRG8Unorm, width / 2u, height / 2u, 1, &cv_in1) != kCVReturnSuccess) {
                if (cv_in0) CFRelease(cv_in0);
                if (cv_in1) CFRelease(cv_in1);
                if (out_error) *out_error = "Failed to bind NV12 CVPixelBuffer planes to Metal";
                return false;
            }
            input_fmt_code = 1u;
            if (eff_range == 0u) {
                eff_range = (pix_fmt == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) ? 2u : 1u;
            }
        } else {
            if (out_error) *out_error = "Unsupported CVPixelBuffer pixel format";
            return false;
        }

        id<MTLTexture> tex0 = cv_in0 ? CVMetalTextureGetTexture(cv_in0) : nil;
        id<MTLTexture> tex1 = cv_in1 ? CVMetalTextureGetTexture(cv_in1) : nil;
        if (tex0 == nil || (input_fmt_code == 1u && tex1 == nil)) {
            if (cv_in0) CFRelease(cv_in0);
            if (cv_in1) CFRelease(cv_in1);
            if (out_error) *out_error = "CVMetalTextureGetTexture returned nil";
            return false;
        }

        id<MTLCommandBuffer> cmd = [impl_->command_queue commandBuffer];
        if (cmd == nil) {
            if (cv_in0) CFRelease(cv_in0);
            if (cv_in1) CFRelease(cv_in1);
            if (out_error) *out_error = "Failed to allocate MTLCommandBuffer";
            return false;
        }

        if (in_frame.ready_sync.sync_kind == LK_NATIVE_SYNC_METAL_SHARED_EVENT &&
            in_frame.ready_sync.handle != 0 &&
            in_frame.ready_sync.value != 0) {
            id<MTLSharedEvent> ready_ev =
                (__bridge id<MTLSharedEvent>)reinterpret_cast<void*>(in_frame.ready_sync.handle);
            [cmd encodeWaitForEvent:ready_ev value:in_frame.ready_sync.value];
        }

        EffectFrameParams eff_params = params;
        eff_params.color_range = eff_range;
        if (in_frame.color_matrix != 0) {
            eff_params.color_matrix = in_frame.color_matrix;
        }

        RenderTarget2D* final_rgba = nullptr;
        const bool pipe_ok = impl_->ExecuteThreePassPipeline(
            cmd, tex0, tex1, nil, input_fmt_code, width, height,
            in_frame.timestamp_us, in_frame.rotation_degrees, eff_params, final_rgba, out_error);
        if (cv_in0) CFRelease(cv_in0);
        if (cv_in1) CFRelease(cv_in1);
        if (!pipe_ok || !final_rgba) {
            return false;
        }

        if (!impl_->EncodeFinalRgbaToPooledNv12(
                cmd,
                *final_rgba,
                eff_params.color_matrix,
                eff_params.color_range,
                0u,
                in_frame.timestamp_us,
                eff_params.output_path,
                out_frame,
                out_error)) {
            return false;
        }

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.native_zero_copy_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }
}

bool MetalEffectRenderer::ProcessCpuToNative(
    const cohavora_video_cpu_frame_v1& in_frame,
    const VideoEffectRenderInput& input,
    lk_native_frame_descriptor* out_frame,
    std::string* out_error) {
    return ProcessCpuToNative(
        in_frame, ConvertRenderInputToFrameParams(input), out_frame, out_error);
}

bool MetalEffectRenderer::ProcessCpuToNative(
    const cohavora_video_cpu_frame_v1& in_frame,
    const EffectFrameParams& params,
    lk_native_frame_descriptor* out_frame,
    std::string* out_error) {
    if (!out_frame) {
        if (out_error) *out_error = "Null out_frame";
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized && !impl_->InitializeInternal(nil, out_error)) {
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    @autoreleasepool {
        id<MTLTexture> t0_tex = nil;
        id<MTLTexture> t1_tex = nil;
        id<MTLTexture> t2_tex = nil;
        uint32_t fmt_code = 0;
        if (!impl_->UploadCpuFrameToTextures(
                in_frame, t0_tex, t1_tex, t2_tex, fmt_code, out_error)) {
            return false;
        }

        id<MTLCommandBuffer> cmd = [impl_->command_queue commandBuffer];
        if (cmd == nil) {
            if (out_error) *out_error = "Failed to allocate MTLCommandBuffer";
            return false;
        }

        RenderTarget2D* final_rgba = nullptr;
        if (!impl_->ExecuteThreePassPipeline(
                cmd, t0_tex, t1_tex, t2_tex, fmt_code,
                in_frame.width, in_frame.height,
                in_frame.timestamp_us, in_frame.rotation_degrees,
                params, final_rgba, out_error) ||
            !final_rgba) {
            return false;
        }

        if (!impl_->EncodeFinalRgbaToPooledNv12(
                cmd,
                *final_rgba,
                params.color_matrix,
                params.color_range,
                0u,
                in_frame.timestamp_us,
                params.output_path,
                out_frame,
                out_error)) {
            return false;
        }

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.cpu_upload_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }
}

bool MetalEffectRenderer::ProcessCpuFrame(
    const cohavora_video_cpu_frame_v1& in_frame,
    const VideoEffectRenderInput& input,
    cohavora_video_cpu_frame_v1* out_frame,
    std::string* out_error) {
    return ProcessCpuToCpuFallback(
        in_frame, ConvertRenderInputToFrameParams(input), out_frame, out_error);
}

bool MetalEffectRenderer::ProcessCpuToCpuFallback(
    const cohavora_video_cpu_frame_v1& in_frame,
    const EffectFrameParams& params,
    cohavora_video_cpu_frame_v1* out_frame,
    std::string* out_error) {
    if (!out_frame) {
        if (out_error) *out_error = "Null out_frame";
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized && !impl_->InitializeInternal(nil, out_error)) {
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    @autoreleasepool {
        id<MTLTexture> t0_tex = nil;
        id<MTLTexture> t1_tex = nil;
        id<MTLTexture> t2_tex = nil;
        uint32_t fmt_code = 0;
        if (!impl_->UploadCpuFrameToTextures(
                in_frame, t0_tex, t1_tex, t2_tex, fmt_code, out_error)) {
            return false;
        }

        id<MTLCommandBuffer> cmd = [impl_->command_queue commandBuffer];
        if (cmd == nil) {
            if (out_error) *out_error = "Failed to allocate MTLCommandBuffer";
            return false;
        }

        RenderTarget2D* final_rgba = nullptr;
        if (!impl_->ExecuteThreePassPipeline(
                cmd, t0_tex, t1_tex, t2_tex, fmt_code,
                in_frame.width, in_frame.height,
                in_frame.timestamp_us, in_frame.rotation_degrees,
                params, final_rgba, out_error) ||
            !final_rgba) {
            return false;
        }

        const uint32_t dst_w = final_rgba->width;
        const uint32_t dst_h = final_rgba->height;
        if (impl_->staging_readback_tex == nil ||
            impl_->staging_readback_w != dst_w ||
            impl_->staging_readback_h != dst_h) {
            COHAVORA_MTL_RELEASE(impl_->staging_readback_tex);
            MTLTextureDescriptor* td =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                   width:dst_w
                                                                  height:dst_h
                                                               mipmapped:NO];
            td.usage = MTLTextureUsageShaderRead;
            td.storageMode = MTLStorageModeShared;
            impl_->staging_readback_tex = [impl_->device newTextureWithDescriptor:td];
            if (impl_->staging_readback_tex == nil) {
                if (out_error) *out_error = "Failed to allocate lazy Metal readback texture";
                return false;
            }
            impl_->staging_readback_w = dst_w;
            impl_->staging_readback_h = dst_h;
        }

        id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
        [blit copyFromTexture:final_rgba->texture
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(dst_w, dst_h, 1)
                    toTexture:impl_->staging_readback_tex
             destinationSlice:0
             destinationLevel:0
            destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];

        const uint32_t row_bytes = dst_w * 4u;
        const MTLRegion region = MTLRegionMake2D(0, 0, dst_w, dst_h);
        if (out_frame->planes[0].data != nullptr &&
            out_frame->planes[0].stride_bytes >= row_bytes &&
            out_frame->planes[0].height_samples >= dst_h) {
            [impl_->staging_readback_tex getBytes:out_frame->planes[0].data
                                      bytesPerRow:out_frame->planes[0].stride_bytes
                                       fromRegion:region
                                      mipmapLevel:0];
        } else {
            impl_->fallback_cpu_buf.resize(size_t{row_bytes} * dst_h);
            [impl_->staging_readback_tex getBytes:impl_->fallback_cpu_buf.data()
                                      bytesPerRow:row_bytes
                                       fromRegion:region
                                      mipmapLevel:0];
            out_frame->planes[0].data = impl_->fallback_cpu_buf.data();
            out_frame->planes[0].stride_bytes = row_bytes;
            out_frame->planes[0].width_samples = dst_w;
            out_frame->planes[0].height_samples = dst_h;
        }

        out_frame->struct_size = sizeof(cohavora_video_cpu_frame_v1);
        out_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA;
        out_frame->width = dst_w;
        out_frame->height = dst_h;
        out_frame->rotation_degrees = 0u;
        out_frame->plane_count = 1u;
        out_frame->timestamp_us = in_frame.timestamp_us;

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.cpu_upload_frames;
        ++impl_->diag.cpu_readback_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }
}

std::shared_ptr<IVideoEffectRenderer> CreateMetalVideoEffectRenderer() {
    auto renderer = std::make_shared<MetalEffectRenderer>();
    if (!renderer->Initialize()) {
        return nullptr;
    }
    return renderer;
}

} // namespace cohavora::plugin

#endif // __APPLE__
