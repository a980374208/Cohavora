// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/inference/coreml_inference_backend.h"
#include "src/render/api/render_native_frame_contract.h"

#if defined(__APPLE__)

#include <TargetConditionals.h>
#import <CoreML/CoreML.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#if __has_feature(objc_arc)
#define COHAVORA_CML_RETAIN(obj) (obj)
#define COHAVORA_CML_RELEASE(obj) \
    do {                          \
        (obj) = nil;              \
    } while (0)
#else
#define COHAVORA_CML_RETAIN(obj) [(obj) retain]
#define COHAVORA_CML_RELEASE(obj) \
    do {                          \
        if ((obj) != nil) {       \
            [(obj) release];      \
            (obj) = nil;          \
        }                         \
    } while (0)
#endif

namespace cohavora::plugin {
namespace {

uint64_t NowMicros() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

void SyncFallbackFaceSlots(const InferenceFrameView& frame, FaceLandmarksResult& out_result) {
    for (auto& f : out_result.faces) {
        f.detected = false;
        f.points.clear();
    }
    if (out_result.detected && !out_result.points.empty()) {
        auto& f0 = out_result.faces[0];
        f0.detected = true;
        f0.confidence = out_result.confidence;
        f0.yaw_deg = out_result.yaw_deg;
        f0.pitch_deg = out_result.pitch_deg;
        f0.roll_deg = out_result.roll_deg;
        f0.face_id = 1;
        f0.face_bbox = out_result.face_bbox;
        f0.tracking_roi = detail::ComputeAlignedRoiFromBoxAndRoll(
            out_result.face_bbox, 0.0f, frame.width, frame.height, 1.45f);
        f0.points = out_result.points;
        out_result.face_count = 1u;
    } else {
        out_result.face_count = 0u;
    }
}

std::string AppleOsVersionString() {
    @autoreleasepool {
        NSString* ver = [[NSProcessInfo processInfo] operatingSystemVersionString];
        return ver ? std::string(ver.UTF8String) : std::string("apple-os");
    }
}

// Dynamic Apple Vision runtime bindings via Foundation NSBundle + NSClassFromString
// (avoids hard-linking Vision.framework in CohavoraPlugins.cmake and avoids external dlopen on iOS).
struct VisionRuntime {
    std::recursive_mutex mutex;
    bool probed = false;
    bool loaded = false;
    Class cls_handler = Nil;
    Class cls_face_landmarks_req = Nil;
    Class cls_person_seg_req = Nil;

    static VisionRuntime& Instance() {
        static VisionRuntime inst;
        return inst;
    }

    bool EnsureLoaded() {
        std::lock_guard<std::recursive_mutex> lock(mutex);
        if (probed) {
            return loaded;
        }
        probed = true;
        @autoreleasepool {
            if (NSClassFromString(@"VNImageRequestHandler") == Nil) {
                NSBundle* vision_bundle =
                    [NSBundle bundleWithPath:@"/System/Library/Frameworks/Vision.framework"];
                if (vision_bundle != nil && ![vision_bundle isLoaded]) {
                    NSError* err = nil;
                    [vision_bundle loadAndReturnError:&err];
                }
            }
            cls_handler = NSClassFromString(@"VNImageRequestHandler");
            cls_face_landmarks_req = NSClassFromString(@"VNDetectFaceLandmarksRequest");
            cls_person_seg_req = NSClassFromString(@"VNGeneratePersonSegmentationRequest");
            loaded = (cls_handler != Nil && cls_face_landmarks_req != Nil);
            return loaded;
        }
    }
};

struct CoreMlModelWrapper {
    MLModel* model = nil;
    NSString* input_name = nil;
    std::vector<NSString*> output_names;
    bool input_is_image = false;
    uint32_t input_width = 0;
    uint32_t input_height = 0;
    detail::TensorLayout input_layout = detail::TensorLayout::NCHW;
    NSURL* temp_compiled_url = nil;

    void Reset() noexcept {
        @autoreleasepool {
            COHAVORA_CML_RELEASE(model);
            COHAVORA_CML_RELEASE(input_name);
            for (NSString* s : output_names) {
                NSString* tmp = s;
                COHAVORA_CML_RELEASE(tmp);
            }
            output_names.clear();
            if (temp_compiled_url != nil) {
                [[NSFileManager defaultManager] removeItemAtURL:temp_compiled_url error:nil];
                COHAVORA_CML_RELEASE(temp_compiled_url);
            }
            input_is_image = false;
            input_width = 0;
            input_height = 0;
            input_layout = detail::TensorLayout::NCHW;
        }
    }
};

bool LoadCoreMlModelFromBlob(
    const ModelBlobView& blob,
    const InferenceSessionOptions& opts,
    uint32_t fallback_w,
    uint32_t fallback_h,
    CoreMlModelWrapper& out_wrap,
    std::string* error_out) {
    out_wrap.Reset();
    if (!blob.IsValid()) {
        return false;
    }

    @autoreleasepool {
        NSError* ns_err = nil;
        NSURL* compiled_url = nil;
        bool owns_temp_url = false;

        // Check if blob encodes a verified local .mlmodelc / .mlmodel path (e.g., extracted .chvpack dir)
        if (blob.size <= 4096) {
            constexpr const char kPrefix[] = "CHVPACK_COREML_PATH:";
            constexpr size_t kPrefixLen = sizeof(kPrefix) - 1;
            const char* raw = reinterpret_cast<const char*>(blob.data);
            std::string candidate(raw, blob.size);
            while (!candidate.empty() && (candidate.back() == '\0' || candidate.back() == '\n' ||
                                          candidate.back() == '\r')) {
                candidate.pop_back();
            }
            if (candidate.rfind(kPrefix, 0) == 0) {
                candidate.erase(0, kPrefixLen);
                if (!candidate.empty() && candidate.find('\0') == std::string::npos) {
                    NSString* ns_path = [NSString stringWithUTF8String:candidate.c_str()];
                    if (ns_path && [[NSFileManager defaultManager] fileExistsAtPath:ns_path]) {
                        NSURL* src_url = [NSURL fileURLWithPath:ns_path];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                        if ([ns_path hasSuffix:@".mlmodel"]) {
                            compiled_url = [MLModel compileModelAtURL:src_url error:&ns_err];
                            owns_temp_url = (compiled_url != nil);
                        } else {
                            compiled_url = src_url;
                        }
#pragma clang diagnostic pop
                    }
                }
            }
        }

        // Otherwise treat blob as raw .mlmodel protobuf bytes and compile to a temporary .mlmodelc
        if (compiled_url == nil) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            NSString* tmp_dir = NSTemporaryDirectory();
            NSString* tmp_name =
                [NSString stringWithFormat:@"cohavora_%@.mlmodel", [[NSUUID UUID] UUIDString]];
            NSURL* tmp_model_url = [NSURL fileURLWithPath:[tmp_dir stringByAppendingPathComponent:tmp_name]];
            NSData* data = [NSData dataWithBytesNoCopy:const_cast<uint8_t*>(blob.data)
                                                length:blob.size
                                          freeWhenDone:NO];
            if ([data writeToURL:tmp_model_url options:NSDataWritingAtomic error:&ns_err]) {
                compiled_url = [MLModel compileModelAtURL:tmp_model_url error:&ns_err];
                [[NSFileManager defaultManager] removeItemAtURL:tmp_model_url error:nil];
                owns_temp_url = (compiled_url != nil);
            }
#pragma clang diagnostic pop
        }

        if (compiled_url == nil) {
            if (error_out && ns_err) {
                *error_out = ns_err.localizedDescription.UTF8String;
            }
            return false;
        }

        MLModelConfiguration* cfg = [[MLModelConfiguration alloc] init];
        cfg.computeUnits = (opts.device_preference == InferenceDevicePreference::CpuOnly)
                               ? MLComputeUnitsCPUOnly
                               : MLComputeUnitsAll;

        MLModel* model = [MLModel modelWithContentsOfURL:compiled_url configuration:cfg error:&ns_err];
        COHAVORA_CML_RELEASE(cfg);
        if (model == nil) {
            if (owns_temp_url) {
                [[NSFileManager defaultManager] removeItemAtURL:compiled_url error:nil];
            }
            if (error_out && ns_err) {
                *error_out = ns_err.localizedDescription.UTF8String;
            }
            return false;
        }

        NSDictionary<NSString*, MLFeatureDescription*>* inputs =
            model.modelDescription.inputDescriptionsByName;
        NSDictionary<NSString*, MLFeatureDescription*>* outputs =
            model.modelDescription.outputDescriptionsByName;
        if (inputs.count == 0 || outputs.count == 0) {
            if (owns_temp_url) {
                [[NSFileManager defaultManager] removeItemAtURL:compiled_url error:nil];
            }
            return false;
        }

        NSString* first_in = inputs.allKeys.firstObject;
        MLFeatureDescription* in_desc = inputs[first_in];
        out_wrap.model = COHAVORA_CML_RETAIN(model);
        out_wrap.input_name = COHAVORA_CML_RETAIN(first_in);
        if (owns_temp_url) {
            out_wrap.temp_compiled_url = COHAVORA_CML_RETAIN(compiled_url);
        }

        NSArray<NSString*>* sorted_out_keys =
            [outputs.allKeys sortedArrayUsingSelector:@selector(compare:)];
        for (NSString* out_key in sorted_out_keys) {
            out_wrap.output_names.push_back(COHAVORA_CML_RETAIN(out_key));
        }

        if (in_desc.type == MLFeatureTypeImage && in_desc.imageConstraint != nil) {
            out_wrap.input_is_image = true;
            out_wrap.input_width = static_cast<uint32_t>(
                std::max<NSInteger>(1, in_desc.imageConstraint.pixelsWide));
            out_wrap.input_height = static_cast<uint32_t>(
                std::max<NSInteger>(1, in_desc.imageConstraint.pixelsHigh));
        } else if (in_desc.type == MLFeatureTypeMultiArray &&
                   in_desc.multiArrayConstraint != nil &&
                   in_desc.multiArrayConstraint.shape.count == 4) {
            NSArray<NSNumber*>* shape = in_desc.multiArrayConstraint.shape;
            if (shape[3].intValue == 3) {
                out_wrap.input_layout = detail::TensorLayout::NHWC;
                out_wrap.input_height = shape[1].intValue > 0 ? shape[1].unsignedIntValue : fallback_h;
                out_wrap.input_width = shape[2].intValue > 0 ? shape[2].unsignedIntValue : fallback_w;
            } else {
                out_wrap.input_layout = detail::TensorLayout::NCHW;
                out_wrap.input_height = shape[2].intValue > 0 ? shape[2].unsignedIntValue : fallback_h;
                out_wrap.input_width = shape[3].intValue > 0 ? shape[3].unsignedIntValue : fallback_w;
            }
        } else {
            out_wrap.input_layout = detail::TensorLayout::NCHW;
            out_wrap.input_width = fallback_w;
            out_wrap.input_height = fallback_h;
        }
        return true;
    }
}

CVPixelBufferRef CreateBgraPixelBufferFromFrame(const InferenceFrameView& frame) noexcept {
    if (!frame.IsValid()) {
        return nullptr;
    }
    NSDictionary* attrs = @{
        (__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
    };
    CVPixelBufferRef pb = nullptr;
    if (CVPixelBufferCreate(
            kCFAllocatorDefault,
            frame.width,
            frame.height,
            kCVPixelFormatType_32BGRA,
            (__bridge CFDictionaryRef)attrs,
            &pb) != kCVReturnSuccess ||
        !pb) {
        return nullptr;
    }
    if (CVPixelBufferLockBaseAddress(pb, 0) != kCVReturnSuccess) {
        CVPixelBufferRelease(pb);
        return nullptr;
    }
    uint8_t* dst_base = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(pb));
    const size_t dst_stride = CVPixelBufferGetBytesPerRow(pb);
    for (uint32_t y = 0; y < frame.height; ++y) {
        uint8_t* row = dst_base + size_t{y} * dst_stride;
        for (uint32_t x = 0; x < frame.width; ++x) {
            uint8_t r = 0, g = 0, b = 0;
            detail::SampleRgbAt(frame, x, y, r, g, b);
            row[size_t{x} * 4u + 0u] = b;
            row[size_t{x} * 4u + 1u] = g;
            row[size_t{x} * 4u + 2u] = r;
            row[size_t{x} * 4u + 3u] = 255u;
        }
    }
    CVPixelBufferUnlockBaseAddress(pb, 0);
    return pb;
}

CVPixelBufferRef CreateResizedBgraPixelBuffer(
    const InferenceFrameView& frame,
    const NormalizedRect& roi,
    uint32_t dst_w,
    uint32_t dst_h) noexcept {
    NSDictionary* attrs = @{
        (__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
    };
    CVPixelBufferRef pb = nullptr;
    if (CVPixelBufferCreate(
            kCFAllocatorDefault,
            dst_w,
            dst_h,
            kCVPixelFormatType_32BGRA,
            (__bridge CFDictionaryRef)attrs,
            &pb) != kCVReturnSuccess ||
        !pb) {
        return nullptr;
    }
    if (CVPixelBufferLockBaseAddress(pb, 0) != kCVReturnSuccess) {
        CVPixelBufferRelease(pb);
        return nullptr;
    }
    const NormalizedRect r = FaceRoiTracker::ClampRect(roi);
    const float roi_w = std::max(1e-4f, r.Width());
    const float roi_h = std::max(1e-4f, r.Height());
    uint8_t* dst_base = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(pb));
    const size_t dst_stride = CVPixelBufferGetBytesPerRow(pb);
    for (uint32_t dy = 0; dy < dst_h; ++dy) {
        const float v = r.y_min + ((static_cast<float>(dy) + 0.5f) / static_cast<float>(dst_h)) * roi_h;
        const uint32_t sy = std::min(
            frame.height - 1u,
            static_cast<uint32_t>(std::clamp(v, 0.0f, 0.99999f) * static_cast<float>(frame.height)));
        uint8_t* row = dst_base + size_t{dy} * dst_stride;
        for (uint32_t dx = 0; dx < dst_w; ++dx) {
            const float u = r.x_min + ((static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_w)) * roi_w;
            const uint32_t sx = std::min(
                frame.width - 1u,
                static_cast<uint32_t>(std::clamp(u, 0.0f, 0.99999f) * static_cast<float>(frame.width)));
            uint8_t cr = 0, cg = 0, cb = 0;
            detail::SampleRgbAt(frame, sx, sy, cr, cg, cb);
            row[size_t{dx} * 4u + 0u] = cb;
            row[size_t{dx} * 4u + 1u] = cg;
            row[size_t{dx} * 4u + 2u] = cr;
            row[size_t{dx} * 4u + 3u] = 255u;
        }
    }
    CVPixelBufferUnlockBaseAddress(pb, 0);
    return pb;
}

CVPixelBufferRef CreateLetterboxedBgraPixelBuffer(
    const InferenceFrameView& frame,
    uint32_t dst_w,
    uint32_t dst_h,
    detail::LetterboxTransform& out_lb,
    const detail::LetterboxTransform* explicit_lb = nullptr) noexcept {
    out_lb = detail::LetterboxTransform{};
    if (frame.width == 0 || frame.height == 0 || dst_w == 0 || dst_h == 0) {
        return nullptr;
    }
    NSDictionary* attrs = @{
        (__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
    };
    CVPixelBufferRef pb = nullptr;
    if (CVPixelBufferCreate(
            kCFAllocatorDefault,
            dst_w,
            dst_h,
            kCVPixelFormatType_32BGRA,
            (__bridge CFDictionaryRef)attrs,
            &pb) != kCVReturnSuccess ||
        !pb) {
        return nullptr;
    }
    if (CVPixelBufferLockBaseAddress(pb, 0) != kCVReturnSuccess) {
        CVPixelBufferRelease(pb);
        return nullptr;
    }
    if (explicit_lb) {
        out_lb = *explicit_lb;
    } else {
        const float src_aspect = static_cast<float>(frame.width) / static_cast<float>(frame.height);
        const float dst_aspect = static_cast<float>(dst_w) / static_cast<float>(dst_h);
        if (src_aspect > dst_aspect) {
            out_lb.scale_x = 1.0f;
            out_lb.scale_y = dst_aspect / src_aspect;
            out_lb.pad_y = 0.5f * (1.0f - out_lb.scale_y);
        } else if (src_aspect < dst_aspect) {
            out_lb.scale_y = 1.0f;
            out_lb.scale_x = src_aspect / dst_aspect;
            out_lb.pad_x = 0.5f * (1.0f - out_lb.scale_x);
        }
    }
    const float fw = static_cast<float>(frame.width);
    const float fh = static_cast<float>(frame.height);
    const uint32_t max_x = frame.width - 1u;
    const uint32_t max_y = frame.height - 1u;
    uint8_t* dst_base = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(pb));
    const size_t dst_stride = CVPixelBufferGetBytesPerRow(pb);
    if (!dst_base || dst_stride < size_t{dst_w} * 4u) {
        CVPixelBufferUnlockBaseAddress(pb, 0);
        CVPixelBufferRelease(pb);
        return nullptr;
    }
    const uint32_t eff_h =
        (out_lb.bottom_replicate_pad > 0u && dst_h > out_lb.bottom_replicate_pad + 16u)
            ? (dst_h - out_lb.bottom_replicate_pad)
            : dst_h;
    for (uint32_t dy = 0; dy < dst_h; ++dy) {
        uint8_t* row = dst_base + size_t{dy} * dst_stride;
        const uint32_t sample_dy =
            (out_lb.bottom_replicate_pad > 0u && dy >= eff_h && out_lb.pad_y <= 1e-4f)
                ? (eff_h - 1u)
                : dy;
        const float tv = (static_cast<float>(sample_dy) + 0.5f) / static_cast<float>(dst_h);
        const float nv = (tv - out_lb.pad_y) / std::max(1e-5f, out_lb.scale_y);
        if (nv < 0.0f || nv > 1.0f) {
            for (uint32_t dx = 0; dx < dst_w; ++dx) {
                row[size_t{dx} * 4u + 0u] = 0u;
                row[size_t{dx} * 4u + 1u] = 0u;
                row[size_t{dx} * 4u + 2u] = 0u;
                row[size_t{dx} * 4u + 3u] = 255u;
            }
            continue;
        }
        const float fy = std::clamp(nv * fh - 0.5f, 0.0f, static_cast<float>(max_y));
        const uint32_t sy0 = static_cast<uint32_t>(fy);
        const uint32_t sy1 = std::min(sy0 + 1u, max_y);
        const float wy = fy - static_cast<float>(sy0);
        for (uint32_t dx = 0; dx < dst_w; ++dx) {
            const float tu = (static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_w);
            const float nu = (tu - out_lb.pad_x) / std::max(1e-5f, out_lb.scale_x);
            if (nu < 0.0f || nu > 1.0f) {
                row[size_t{dx} * 4u + 0u] = 0u;
                row[size_t{dx} * 4u + 1u] = 0u;
                row[size_t{dx} * 4u + 2u] = 0u;
                row[size_t{dx} * 4u + 3u] = 255u;
                continue;
            }
            const float fx = std::clamp(nu * fw - 0.5f, 0.0f, static_cast<float>(max_x));
            const uint32_t sx0 = static_cast<uint32_t>(fx);
            const uint32_t sx1 = std::min(sx0 + 1u, max_x);
            const float wx = fx - static_cast<float>(sx0);
            uint8_t r00 = 0, g00 = 0, b00 = 0, r10 = 0, g10 = 0, b10 = 0;
            uint8_t r01 = 0, g01 = 0, b01 = 0, r11 = 0, g11 = 0, b11 = 0;
            detail::SampleRgbAt(frame, sx0, sy0, r00, g00, b00);
            detail::SampleRgbAt(frame, sx1, sy0, r10, g10, b10);
            detail::SampleRgbAt(frame, sx0, sy1, r01, g01, b01);
            detail::SampleRgbAt(frame, sx1, sy1, r11, g11, b11);
            const float w00 = (1.0f - wx) * (1.0f - wy);
            const float w10 = wx * (1.0f - wy);
            const float w01 = (1.0f - wx) * wy;
            const float w11 = wx * wy;
            row[size_t{dx} * 4u + 0u] = static_cast<uint8_t>(std::clamp(std::lround(b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11), 0L, 255L));
            row[size_t{dx} * 4u + 1u] = static_cast<uint8_t>(std::clamp(std::lround(g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11), 0L, 255L));
            row[size_t{dx} * 4u + 2u] = static_cast<uint8_t>(std::clamp(std::lround(r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11), 0L, 255L));
            row[size_t{dx} * 4u + 3u] = 255u;
        }
    }
    CVPixelBufferUnlockBaseAddress(pb, 0);
    return pb;
}

CVPixelBufferRef CreateRotatedBgraPixelBuffer(
    const InferenceFrameView& frame,
    const OrientedFaceRoi& roi,
    uint32_t dst_w,
    uint32_t dst_h) noexcept {
    if (!roi.valid) {
        return CreateResizedBgraPixelBuffer(
            frame,
            NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f},
            dst_w, dst_h);
    }
    NSDictionary* attrs = @{
        (__bridge NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
    };
    CVPixelBufferRef pb = nullptr;
    if (CVPixelBufferCreate(
            kCFAllocatorDefault,
            dst_w,
            dst_h,
            kCVPixelFormatType_32BGRA,
            (__bridge CFDictionaryRef)attrs,
            &pb) != kCVReturnSuccess ||
        !pb) {
        return nullptr;
    }
    if (CVPixelBufferLockBaseAddress(pb, 0) != kCVReturnSuccess) {
        CVPixelBufferRelease(pb);
        return nullptr;
    }
    const float fw = static_cast<float>(frame.width);
    const float fh = static_cast<float>(frame.height);
    const float roi_w_px = std::max(4.0f, roi.width * fw);
    const float roi_h_px = std::max(4.0f, roi.height * fh);
    const float cx_px = roi.cx * fw;
    const float cy_px = roi.cy * fh;
    const float cos_r = std::cos(roi.roll_rad);
    const float sin_r = std::sin(roi.roll_rad);
    uint8_t* dst_base = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(pb));
    const size_t dst_stride = CVPixelBufferGetBytesPerRow(pb);
    for (uint32_t dy = 0; dy < dst_h; ++dy) {
        const float ly = (((static_cast<float>(dy) + 0.5f) / static_cast<float>(dst_h)) - 0.5f) * roi_h_px;
        uint8_t* row = dst_base + size_t{dy} * dst_stride;
        for (uint32_t dx = 0; dx < dst_w; ++dx) {
            const float lx = (((static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_w)) - 0.5f) * roi_w_px;
            const float sx_f = cx_px + lx * cos_r - ly * sin_r;
            const float sy_f = cy_px + lx * sin_r + ly * cos_r;
            const uint32_t sx = static_cast<uint32_t>(std::clamp(sx_f, 0.0f, fw - 1.0f));
            const uint32_t sy = static_cast<uint32_t>(std::clamp(sy_f, 0.0f, fh - 1.0f));
            uint8_t cr = 0, cg = 0, cb = 0;
            detail::SampleRgbAt(frame, sx, sy, cr, cg, cb);
            row[size_t{dx} * 4u + 0u] = cb;
            row[size_t{dx} * 4u + 1u] = cg;
            row[size_t{dx} * 4u + 2u] = cr;
            row[size_t{dx} * 4u + 3u] = 255u;
        }
    }
    CVPixelBufferUnlockBaseAddress(pb, 0);
    return pb;
}

bool ExtractCoreMlFloatArray(MLMultiArray* arr, std::vector<float>& out_floats) {
    if (arr == nil) {
        return false;
    }
    const NSInteger count = arr.count;
    if (count <= 0) {
        return false;
    }
    out_floats.resize(static_cast<size_t>(count));
    if (arr.dataType == MLMultiArrayDataTypeFloat32) {
        const float* ptr = static_cast<const float*>(arr.dataPointer);
        if (!ptr) return false;
        std::memcpy(out_floats.data(), ptr, static_cast<size_t>(count) * sizeof(float));
        return true;
    }
    for (NSInteger i = 0; i < count; ++i) {
        out_floats[static_cast<size_t>(i)] = [arr[i] floatValue];
    }
    return true;
}

// Converts Vision region points (bottom-left relative to face bbox) to top-left normalized image coords.
std::vector<InferencePoint2f> ExtractVisionRegionPoints(id region, CGRect face_bbox) {
    std::vector<InferencePoint2f> pts;
    if (region == nil) {
        return pts;
    }
    SEL sel_count = sel_registerName("pointCount");
    SEL sel_pts = sel_registerName("normalizedPoints");
    if (![region respondsToSelector:sel_count] || ![region respondsToSelector:sel_pts]) {
        return pts;
    }
    const NSUInteger count = ((NSUInteger(*)(id, SEL))objc_msgSend)(region, sel_count);
    const CGPoint* raw = ((const CGPoint*(*)(id, SEL))objc_msgSend)(region, sel_pts);
    if (count == 0 || raw == nullptr) {
        return pts;
    }
    pts.reserve(static_cast<size_t>(count));
    for (NSUInteger i = 0; i < count; ++i) {
        const float ix = static_cast<float>(face_bbox.origin.x + raw[i].x * face_bbox.size.width);
        const float iy = static_cast<float>(1.0 - (face_bbox.origin.y + raw[i].y * face_bbox.size.height));
        pts.push_back(InferencePoint2f{
            std::clamp(ix, 0.0f, 1.0f),
            std::clamp(iy, 0.0f, 1.0f),
            0.0f,
        });
    }
    return pts;
}

InferencePoint2f AveragePoints(const std::vector<InferencePoint2f>& pts) noexcept {
    if (pts.empty()) {
        return InferencePoint2f{0.5f, 0.5f, 0.0f};
    }
    float sx = 0.0f;
    float sy = 0.0f;
    for (const auto& p : pts) {
        sx += p.x;
        sy += p.y;
    }
    const float inv = 1.0f / static_cast<float>(pts.size());
    return InferencePoint2f{sx * inv, sy * inv, 0.0f};
}

InferencePoint2f SamplePolylineAt(const std::vector<InferencePoint2f>& pts, float t) noexcept {
    if (pts.empty()) {
        return InferencePoint2f{0.5f, 0.5f, 0.0f};
    }
    if (pts.size() == 1) {
        return pts[0];
    }
    const float clamped = std::clamp(t, 0.0f, 1.0f) * static_cast<float>(pts.size() - 1);
    const size_t i0 = static_cast<size_t>(std::floor(clamped));
    const size_t i1 = std::min(pts.size() - 1, i0 + 1);
    const float f = clamped - static_cast<float>(i0);
    return InferencePoint2f{
        pts[i0].x + (pts[i1].x - pts[i0].x) * f,
        pts[i0].y + (pts[i1].y - pts[i0].y) * f,
        0.0f,
    };
}

// Populates canonical 468-slot MediaPipe FaceMesh indices consumed by FaceReshapeMeshSolver.
void PopulateFaceMesh468FromVision(
    id landmarks,
    CGRect face_bbox,
    const NormalizedRect& top_left_bbox,
    std::vector<InferencePoint2f>& out_points) {
    out_points.assign(468, InferencePoint2f{
        0.5f * (top_left_bbox.x_min + top_left_bbox.x_max),
        0.5f * (top_left_bbox.y_min + top_left_bbox.y_max),
        0.0f,
    });

    auto get_region = [&](const char* sel_name) -> std::vector<InferencePoint2f> {
        SEL s = sel_registerName(sel_name);
        if (![landmarks respondsToSelector:s]) {
            return {};
        }
        id reg = ((id(*)(id, SEL))objc_msgSend)(landmarks, s);
        return ExtractVisionRegionPoints(reg, face_bbox);
    };

    const auto left_eye = get_region("leftEye");
    const auto right_eye = get_region("rightEye");
    const auto left_brow = get_region("leftEyebrow");
    const auto right_brow = get_region("rightEyebrow");
    const auto nose = get_region("nose");
    const auto nose_crest = get_region("noseCrest");
    const auto outer_lips = get_region("outerLips");
    const auto contour = get_region("faceContour");

    // Left eye (MediaPipe 33=outer, 133=inner, 159=upper, 145=lower)
    if (!left_eye.empty()) {
        auto min_x_it = std::min_element(left_eye.begin(), left_eye.end(),
                                         [](const auto& a, const auto& b) { return a.x < b.x; });
        auto max_x_it = std::max_element(left_eye.begin(), left_eye.end(),
                                         [](const auto& a, const auto& b) { return a.x < b.x; });
        auto min_y_it = std::min_element(left_eye.begin(), left_eye.end(),
                                         [](const auto& a, const auto& b) { return a.y < b.y; });
        auto max_y_it = std::max_element(left_eye.begin(), left_eye.end(),
                                         [](const auto& a, const auto& b) { return a.y < b.y; });
        out_points[33] = *min_x_it;
        out_points[133] = *max_x_it;
        out_points[159] = *min_y_it;
        out_points[145] = *max_y_it;
    }

    // Right eye (MediaPipe 362=inner, 263=outer, 386=upper, 374=lower)
    if (!right_eye.empty()) {
        auto min_x_it = std::min_element(right_eye.begin(), right_eye.end(),
                                         [](const auto& a, const auto& b) { return a.x < b.x; });
        auto max_x_it = std::max_element(right_eye.begin(), right_eye.end(),
                                         [](const auto& a, const auto& b) { return a.x < b.x; });
        auto min_y_it = std::min_element(right_eye.begin(), right_eye.end(),
                                         [](const auto& a, const auto& b) { return a.y < b.y; });
        auto max_y_it = std::max_element(right_eye.begin(), right_eye.end(),
                                         [](const auto& a, const auto& b) { return a.y < b.y; });
        out_points[362] = *min_x_it;
        out_points[263] = *max_x_it;
        out_points[386] = *min_y_it;
        out_points[374] = *max_y_it;
    }

    // Eyebrows (left: 70, 105, 107; right: 336, 334, 300)
    if (!left_brow.empty()) {
        out_points[70] = SamplePolylineAt(left_brow, 0.1f);
        out_points[105] = SamplePolylineAt(left_brow, 0.5f);
        out_points[107] = SamplePolylineAt(left_brow, 0.9f);
    }
    if (!right_brow.empty()) {
        out_points[336] = SamplePolylineAt(right_brow, 0.1f);
        out_points[334] = SamplePolylineAt(right_brow, 0.5f);
        out_points[300] = SamplePolylineAt(right_brow, 0.9f);
    }

    // Nose (1=tip, 2=base, 98/129=left alar, 327/358=right alar)
    if (!nose_crest.empty()) {
        out_points[1] = nose_crest.back();
    } else if (!nose.empty()) {
        out_points[1] = AveragePoints(nose);
    }
    if (!nose.empty()) {
        auto min_x_it = std::min_element(nose.begin(), nose.end(),
                                         [](const auto& a, const auto& b) { return a.x < b.x; });
        auto max_x_it = std::max_element(nose.begin(), nose.end(),
                                         [](const auto& a, const auto& b) { return a.x < b.x; });
        auto max_y_it = std::max_element(nose.begin(), nose.end(),
                                         [](const auto& a, const auto& b) { return a.y < b.y; });
        out_points[2] = *max_y_it;
        out_points[98] = *min_x_it;
        out_points[129] = *min_x_it;
        out_points[327] = *max_x_it;
        out_points[358] = *max_x_it;
    }

    // Mouth (61=left, 291=right, 0=upper, 17=lower)
    if (!outer_lips.empty()) {
        auto min_x_it = std::min_element(outer_lips.begin(), outer_lips.end(),
                                         [](const auto& a, const auto& b) { return a.x < b.x; });
        auto max_x_it = std::max_element(outer_lips.begin(), outer_lips.end(),
                                         [](const auto& a, const auto& b) { return a.x < b.x; });
        auto min_y_it = std::min_element(outer_lips.begin(), outer_lips.end(),
                                         [](const auto& a, const auto& b) { return a.y < b.y; });
        auto max_y_it = std::max_element(outer_lips.begin(), outer_lips.end(),
                                         [](const auto& a, const auto& b) { return a.y < b.y; });
        out_points[61] = *min_x_it;
        out_points[291] = *max_x_it;
        out_points[0] = *min_y_it;
        out_points[17] = *max_y_it;
    }

    // Contour & Facial Oval 24
    const float cx = 0.5f * (top_left_bbox.x_min + top_left_bbox.x_max);
    const float cy = 0.5f * (top_left_bbox.y_min + top_left_bbox.y_max);
    const float bw = top_left_bbox.Width();
    const float bh = top_left_bbox.Height();

    if (contour.size() >= 7) {
        // Vision faceContour runs from left temple -> chin -> right temple
        const InferencePoint2f l_temple = SamplePolylineAt(contour, 0.0f);
        const InferencePoint2f l_cheek = SamplePolylineAt(contour, 0.14f);
        const InferencePoint2f l_jaw1 = SamplePolylineAt(contour, 0.25f);
        const InferencePoint2f l_jaw2 = SamplePolylineAt(contour, 0.34f);
        const InferencePoint2f l_chin = SamplePolylineAt(contour, 0.43f);
        const InferencePoint2f chin = SamplePolylineAt(contour, 0.50f);
        const InferencePoint2f r_chin = SamplePolylineAt(contour, 0.57f);
        const InferencePoint2f r_jaw2 = SamplePolylineAt(contour, 0.66f);
        const InferencePoint2f r_jaw1 = SamplePolylineAt(contour, 0.75f);
        const InferencePoint2f r_cheek = SamplePolylineAt(contour, 0.86f);
        const InferencePoint2f r_temple = SamplePolylineAt(contour, 1.0f);

        out_points[152] = chin;
        out_points[149] = l_chin;
        out_points[136] = l_jaw2;
        out_points[58] = l_jaw1;
        out_points[172] = l_jaw1;
        out_points[132] = l_cheek;
        out_points[93] = l_cheek;
        out_points[234] = l_temple;
        out_points[50] = l_cheek;
        out_points[205] = l_cheek;

        out_points[378] = r_chin;
        out_points[365] = r_jaw2;
        out_points[288] = r_jaw1;
        out_points[397] = r_jaw1;
        out_points[361] = r_cheek;
        out_points[323] = r_cheek;
        out_points[454] = r_temple;
        out_points[280] = r_cheek;
        out_points[425] = r_cheek;
    } else {
        out_points[152] = InferencePoint2f{cx, std::clamp(top_left_bbox.y_max - 0.02f * bh, 0.0f, 1.0f), 0.0f};
    }

    // Forehead crown & upper oval (indices 10, 338, 297, 332, 284, 251, 21, 54, 103, 67, 109)
    const float crown_y = std::clamp(top_left_bbox.y_min + 0.04f * bh, 0.0f, 1.0f);
    out_points[10] = InferencePoint2f{cx, crown_y, 0.0f};
    out_points[338] = InferencePoint2f{std::clamp(cx + 0.14f * bw, 0.0f, 1.0f), std::clamp(crown_y + 0.02f * bh, 0.0f, 1.0f), 0.0f};
    out_points[297] = InferencePoint2f{std::clamp(cx + 0.26f * bw, 0.0f, 1.0f), std::clamp(crown_y + 0.06f * bh, 0.0f, 1.0f), 0.0f};
    out_points[332] = InferencePoint2f{std::clamp(cx + 0.36f * bw, 0.0f, 1.0f), std::clamp(crown_y + 0.12f * bh, 0.0f, 1.0f), 0.0f};
    out_points[284] = InferencePoint2f{std::clamp(cx + 0.43f * bw, 0.0f, 1.0f), std::clamp(crown_y + 0.20f * bh, 0.0f, 1.0f), 0.0f};
    out_points[251] = InferencePoint2f{std::clamp(cx + 0.46f * bw, 0.0f, 1.0f), std::clamp(cy - 0.16f * bh, 0.0f, 1.0f), 0.0f};

    out_points[109] = InferencePoint2f{std::clamp(cx - 0.14f * bw, 0.0f, 1.0f), std::clamp(crown_y + 0.02f * bh, 0.0f, 1.0f), 0.0f};
    out_points[67] = InferencePoint2f{std::clamp(cx - 0.26f * bw, 0.0f, 1.0f), std::clamp(crown_y + 0.06f * bh, 0.0f, 1.0f), 0.0f};
    out_points[103] = InferencePoint2f{std::clamp(cx - 0.36f * bw, 0.0f, 1.0f), std::clamp(crown_y + 0.12f * bh, 0.0f, 1.0f), 0.0f};
    out_points[54] = InferencePoint2f{std::clamp(cx - 0.43f * bw, 0.0f, 1.0f), std::clamp(crown_y + 0.20f * bh, 0.0f, 1.0f), 0.0f};
    out_points[21] = InferencePoint2f{std::clamp(cx - 0.46f * bw, 0.0f, 1.0f), std::clamp(cy - 0.16f * bh, 0.0f, 1.0f), 0.0f};
}

} // namespace

struct CoreMlInferenceBackend::Impl {
    mutable std::recursive_mutex mutex;
    InferenceSessionOptions options{};
    FaceRoiTracker tracker{};
    bool vision_loaded = false;
    bool vision_seg_available = false;
    std::string os_version;

    CoreMlModelWrapper seg_model{};
    bool seg_zero_to_one = true;
    uint32_t seg_bottom_replicate_pad = 0u;
    CoreMlModelWrapper det_model{};
    CoreMlModelWrapper landmark_model{};

    std::vector<float> float_scratch;
    std::vector<uint8_t> u8_scratch;
    std::vector<float> out_float_scratch;
    std::vector<std::vector<float>> multi_out_scratch;
    detail::SegmentationPostProcessScratch seg_post_scratch;
    uint64_t native_frame_counter = 0;

    void ShutdownLocked() noexcept {
        seg_model.Reset();
        seg_zero_to_one = true;
        seg_bottom_replicate_pad = 0u;
        det_model.Reset();
        landmark_model.Reset();
        tracker.Reset();
        native_frame_counter = 0;
        std::vector<float>{}.swap(float_scratch);
        std::vector<uint8_t>{}.swap(u8_scratch);
        std::vector<float>{}.swap(out_float_scratch);
        std::vector<std::vector<float>>{}.swap(multi_out_scratch);
        seg_post_scratch.Release();
    }

    bool MapPixelBufferLocked(CVPixelBufferRef pb,
                              int64_t timestamp_us,
                              uint64_t frame_index,
                              InferenceFrameView& out_view) {
        const OSType pix_fmt = CVPixelBufferGetPixelFormatType(pb);
        const uint32_t w = static_cast<uint32_t>(CVPixelBufferGetWidth(pb));
        const uint32_t h = static_cast<uint32_t>(CVPixelBufferGetHeight(pb));
        if (w == 0 || h == 0) {
            return false;
        }
        out_view = {};
        out_view.width = w;
        out_view.height = h;
        out_view.timestamp_us = timestamp_us;
        out_view.frame_index = frame_index;

        if (CVPixelBufferIsPlanar(pb) && CVPixelBufferGetPlaneCount(pb) >= 2 &&
            (pix_fmt == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ||
             pix_fmt == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange)) {
            out_view.format = InferencePixelFormat::Nv12;
            out_view.data[0] = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pb, 0));
            out_view.data[1] = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pb, 1));
            out_view.stride_bytes[0] = static_cast<uint32_t>(CVPixelBufferGetBytesPerRowOfPlane(pb, 0));
            out_view.stride_bytes[1] = static_cast<uint32_t>(CVPixelBufferGetBytesPerRowOfPlane(pb, 1));
            return out_view.data[0] != nullptr && out_view.data[1] != nullptr;
        }
        if (pix_fmt == kCVPixelFormatType_32RGBA) {
            out_view.format = InferencePixelFormat::Rgba32;
            out_view.data[0] = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(pb));
            out_view.stride_bytes[0] = static_cast<uint32_t>(CVPixelBufferGetBytesPerRow(pb));
            return out_view.data[0] != nullptr;
        }
        if (pix_fmt == kCVPixelFormatType_32BGRA) {
            const uint8_t* src_base = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(pb));
            const size_t src_stride = CVPixelBufferGetBytesPerRow(pb);
            if (!src_base || src_stride < size_t{w} * 4u) {
                return false;
            }
            u8_scratch.resize(size_t{w} * h * 3u);
            for (uint32_t y = 0; y < h; ++y) {
                const uint8_t* srow = src_base + size_t{y} * src_stride;
                uint8_t* drow = u8_scratch.data() + size_t{y} * w * 3u;
                for (uint32_t x = 0; x < w; ++x) {
                    drow[size_t{x} * 3u + 0u] = srow[size_t{x} * 4u + 2u];
                    drow[size_t{x} * 3u + 1u] = srow[size_t{x} * 4u + 1u];
                    drow[size_t{x} * 3u + 2u] = srow[size_t{x} * 4u + 0u];
                }
            }
            out_view.format = InferencePixelFormat::Rgb24;
            out_view.data[0] = u8_scratch.data();
            out_view.stride_bytes[0] = w * 3u;
            return true;
        }
        return false;
    }

    bool RunCoreMlModel(
        CoreMlModelWrapper& wrap,
        const InferenceFrameView& frame,
        const OrientedFaceRoi& roi,
        bool zero_to_one,
        std::vector<float>& out_floats,
        uint32_t& out_c,
        uint32_t& out_h,
        uint32_t& out_w,
        detail::TensorLayout& out_layout,
        std::vector<std::vector<float>>* out_all_floats = nullptr,
        bool use_letterbox = false,
        detail::LetterboxTransform* out_letterbox = nullptr,
        float max_aspect_stretch = 1.0f,
        uint32_t bottom_replicate_pad = 0u) {
        if (out_letterbox) {
            *out_letterbox = detail::LetterboxTransform{};
        }
        if (wrap.model == nil || wrap.input_name == nil || wrap.output_names.empty()) {
            return false;
        }
        @autoreleasepool {
            MLFeatureValue* in_val = nil;
            const bool use_capped_lb = use_letterbox && (max_aspect_stretch > 1.0f);
            detail::LetterboxTransform req_lb{};
            bool do_letterbox = false;
            if (use_capped_lb) {
                req_lb = detail::ComputeSegmentationLetterbox(
                    frame.width, frame.height, wrap.input_width, wrap.input_height,
                    max_aspect_stretch, bottom_replicate_pad);
                do_letterbox = !detail::IsIdentityLetterbox(req_lb);
            } else {
                do_letterbox = use_letterbox && (frame.width != frame.height);
            }
            if (wrap.input_is_image) {
                detail::LetterboxTransform lb{};
                CVPixelBufferRef pb = do_letterbox
                    ? CreateLetterboxedBgraPixelBuffer(
                          frame, wrap.input_width, wrap.input_height, lb,
                          use_capped_lb ? &req_lb : nullptr)
                    : CreateRotatedBgraPixelBuffer(frame, roi, wrap.input_width, wrap.input_height);
                if (!pb) return false;
                if (do_letterbox && out_letterbox) {
                    *out_letterbox = lb;
                }
                in_val = [MLFeatureValue featureValueWithPixelBuffer:pb];
                CVPixelBufferRelease(pb);
            } else {
                if (do_letterbox) {
                    if (use_capped_lb) {
                        detail::LetterboxResizeNormalizeRgbFloatWithTransform(
                            frame, wrap.input_width, wrap.input_height,
                            wrap.input_layout, zero_to_one, req_lb, float_scratch);
                        if (out_letterbox) {
                            *out_letterbox = req_lb;
                        }
                    } else {
                        const auto lb = detail::LetterboxResizeNormalizeRgbFloat(
                            frame, wrap.input_width, wrap.input_height,
                            wrap.input_layout, zero_to_one, float_scratch);
                        if (out_letterbox) {
                            *out_letterbox = lb;
                        }
                    }
                } else {
                    detail::CropRotateNormalizeRgbFloat(
                        frame, roi, wrap.input_width, wrap.input_height,
                        wrap.input_layout, zero_to_one, float_scratch);
                }
                NSArray<NSNumber*>* shape = nil;
                if (wrap.input_layout == detail::TensorLayout::NHWC) {
                    shape = @[@1, @(wrap.input_height), @(wrap.input_width), @3];
                } else {
                    shape = @[@1, @3, @(wrap.input_height), @(wrap.input_width)];
                }
                NSError* arr_err = nil;
                MLMultiArray* arr = [[MLMultiArray alloc] initWithDataPointer:float_scratch.data()
                                                                        shape:shape
                                                                     dataType:MLMultiArrayDataTypeFloat32
                                                                      strides:(wrap.input_layout == detail::TensorLayout::NHWC
                                                                                   ? @[@(wrap.input_height * wrap.input_width * 3),
                                                                                       @(wrap.input_width * 3), @3, @1]
                                                                                   : @[@(3 * wrap.input_height * wrap.input_width),
                                                                                       @(wrap.input_height * wrap.input_width),
                                                                                       @(wrap.input_width), @1])
                                                                  deallocator:nil
                                                                        error:&arr_err];
                if (arr == nil) {
                    return false;
                }
                in_val = [MLFeatureValue featureValueWithMultiArray:arr];
                COHAVORA_CML_RELEASE(arr);
            }

            NSError* pred_err = nil;
            MLDictionaryFeatureProvider* provider = [[MLDictionaryFeatureProvider alloc]
                initWithDictionary:@{wrap.input_name : in_val}
                             error:&pred_err];
            if (provider == nil) {
                return false;
            }
            id<MLFeatureProvider> out_provider =
                [wrap.model predictionFromFeatures:provider error:&pred_err];
            COHAVORA_CML_RELEASE(provider);
            if (out_provider == nil) {
                return false;
            }

            if (out_all_floats) {
                out_all_floats->resize(wrap.output_names.size());
                bool any_ok = false;
                for (size_t i = 0; i < wrap.output_names.size(); ++i) {
                    (*out_all_floats)[i].clear();
                    MLFeatureValue* fv = [out_provider featureValueForName:wrap.output_names[i]];
                    if (fv && fv.multiArrayValue &&
                        ExtractCoreMlFloatArray(fv.multiArrayValue, (*out_all_floats)[i])) {
                        any_ok = true;
                    }
                }
                return any_ok;
            }

            MLFeatureValue* fv0 = [out_provider featureValueForName:wrap.output_names[0]];
            if (fv0 == nil) {
                return false;
            }
            if (fv0.type == MLFeatureTypeImage && fv0.imageBufferValue != nullptr) {
                CVPixelBufferRef mpb = fv0.imageBufferValue;
                if (CVPixelBufferLockBaseAddress(mpb, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
                    return false;
                }
                const uint32_t mw = static_cast<uint32_t>(CVPixelBufferGetWidth(mpb));
                const uint32_t mh = static_cast<uint32_t>(CVPixelBufferGetHeight(mpb));
                const size_t mstride = CVPixelBufferGetBytesPerRow(mpb);
                const uint8_t* mbase = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(mpb));
                out_floats.resize(size_t{mw} * mh);
                for (uint32_t y = 0; y < mh; ++y) {
                    const uint8_t* row = mbase + size_t{y} * mstride;
                    for (uint32_t x = 0; x < mw; ++x) {
                        out_floats[size_t{y} * mw + x] = static_cast<float>(row[x]) / 255.0f;
                    }
                }
                CVPixelBufferUnlockBaseAddress(mpb, kCVPixelBufferLock_ReadOnly);
                out_c = 1;
                out_w = mw;
                out_h = mh;
                out_layout = detail::TensorLayout::NCHW;
                return true;
            }

            MLMultiArray* out_arr = fv0.multiArrayValue;
            if (!ExtractCoreMlFloatArray(out_arr, out_floats)) {
                return false;
            }
            NSArray<NSNumber*>* oshape = out_arr.shape;
            out_c = 1;
            out_w = wrap.input_width;
            out_h = wrap.input_height;
            out_layout = detail::TensorLayout::NCHW;
            if (oshape.count == 4) {
                if (oshape[3].intValue <= 2 && oshape[1].intValue > 4 && oshape[2].intValue > 4) {
                    out_layout = detail::TensorLayout::NHWC;
                    out_h = static_cast<uint32_t>(oshape[1].unsignedIntValue);
                    out_w = static_cast<uint32_t>(oshape[2].unsignedIntValue);
                    out_c = static_cast<uint32_t>(std::max<int>(1, oshape[3].intValue));
                } else {
                    out_layout = detail::TensorLayout::NCHW;
                    out_c = static_cast<uint32_t>(std::max<int>(1, oshape[1].intValue));
                    out_h = static_cast<uint32_t>(std::max<int>(1, oshape[2].intValue));
                    out_w = static_cast<uint32_t>(std::max<int>(1, oshape[3].intValue));
                }
            }
            return true;
        }
    }

    bool RunVisionSegmentationOnPixelBuffer(CVPixelBufferRef pb, SegmentationResult& out_result) {
        auto& vrt = VisionRuntime::Instance();
        if (!pb || !vision_loaded || !vision_seg_available || vrt.cls_handler == Nil ||
            vrt.cls_person_seg_req == Nil) {
            return false;
        }
        @autoreleasepool {
            id req = [[vrt.cls_person_seg_req alloc] init];
            SEL sel_quality = sel_registerName("setQualityLevel:");
            if ([req respondsToSelector:sel_quality]) {
                // VNGeneratePersonSegmentationRequestQualityLevelBalanced == 1
                ((void (*)(id, SEL, NSUInteger))objc_msgSend)(req, sel_quality, 1);
            }
            SEL sel_fmt = sel_registerName("setOutputPixelFormat:");
            if ([req respondsToSelector:sel_fmt]) {
                ((void (*)(id, SEL, OSType))objc_msgSend)(
                    req, sel_fmt, kCVPixelFormatType_OneComponent8);
            }

            id handler = ((id (*)(id, SEL, CVPixelBufferRef, NSDictionary*))objc_msgSend)(
                [vrt.cls_handler alloc],
                sel_registerName("initWithCVPixelBuffer:options:"),
                pb,
                @{});
            if (handler == nil) {
                COHAVORA_CML_RELEASE(req);
                return false;
            }

            NSError* err = nil;
            BOOL ok = ((BOOL (*)(id, SEL, NSArray*, NSError**))objc_msgSend)(
                handler, sel_registerName("performRequests:error:"), @[req], &err);
            COHAVORA_CML_RELEASE(handler);
            if (!ok) {
                COHAVORA_CML_RELEASE(req);
                return false;
            }

            NSArray* results = ((NSArray* (*)(id, SEL))objc_msgSend)(
                req, sel_registerName("results"));
            id obs = results.firstObject;
            SEL sel_pb = sel_registerName("pixelBuffer");
            if (obs == nil || ![obs respondsToSelector:sel_pb]) {
                COHAVORA_CML_RELEASE(req);
                return false;
            }
            CVPixelBufferRef mask_pb = ((CVPixelBufferRef(*)(id, SEL))objc_msgSend)(obs, sel_pb);
            if (!mask_pb ||
                CVPixelBufferLockBaseAddress(mask_pb, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
                COHAVORA_CML_RELEASE(req);
                return false;
            }

            const uint32_t src_w = static_cast<uint32_t>(CVPixelBufferGetWidth(mask_pb));
            const uint32_t src_h = static_cast<uint32_t>(CVPixelBufferGetHeight(mask_pb));
            const size_t src_stride = CVPixelBufferGetBytesPerRow(mask_pb);
            const uint8_t* src_base =
                static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(mask_pb));
            if (src_w == 0u || src_h == 0u || src_base == nullptr || src_stride < src_w) {
                CVPixelBufferUnlockBaseAddress(mask_pb, kCVPixelBufferLock_ReadOnly);
                COHAVORA_CML_RELEASE(req);
                return false;
            }

            const uint32_t dst_w = std::max<uint32_t>(16u, options.seg_input_width);
            const uint32_t dst_h = std::max<uint32_t>(16u, options.seg_input_height);
            out_result.mask_width = dst_w;
            out_result.mask_height = dst_h;
            out_result.mask_u8.resize(size_t{dst_w} * dst_h);

            double sum_fg = 0.0;
            for (uint32_t dy = 0; dy < dst_h; ++dy) {
                const uint32_t sy = std::min(
                    src_h - 1u,
                    static_cast<uint32_t>((uint64_t{dy} * src_h) / dst_h));
                const uint8_t* srow = src_base + size_t{sy} * src_stride;
                for (uint32_t dx = 0; dx < dst_w; ++dx) {
                    const uint32_t sx = std::min(
                        src_w - 1u,
                        static_cast<uint32_t>((uint64_t{dx} * src_w) / dst_w));
                    const uint8_t v = srow[sx];
                    out_result.mask_u8[size_t{dy} * dst_w + dx] = v;
                    sum_fg += static_cast<double>(v) / 255.0;
                }
            }
            CVPixelBufferUnlockBaseAddress(mask_pb, kCVPixelBufferLock_ReadOnly);
            COHAVORA_CML_RELEASE(req);

            out_result.mean_foreground_ratio =
                static_cast<float>(sum_fg / static_cast<double>(size_t{dst_w} * dst_h));
            out_result.used_hardware_ep = (options.device_preference != InferenceDevicePreference::CpuOnly);
            out_result.used_fallback_heuristic = false;
            return true;
        }
    }

    bool RunVisionSegmentation(const InferenceFrameView& frame, SegmentationResult& out_result) {
        CVPixelBufferRef pb = CreateBgraPixelBufferFromFrame(frame);
        if (!pb) {
            return false;
        }
        const bool ok = RunVisionSegmentationOnPixelBuffer(pb, out_result);
        CVPixelBufferRelease(pb);
        return ok;
    }

    bool RunVisionFaceLandmarksOnPixelBuffer(CVPixelBufferRef pb,
                                             uint64_t frame_index,
                                             uint32_t frame_w,
                                             uint32_t frame_h,
                                             FaceLandmarksResult& out_result) {
        auto& vrt = VisionRuntime::Instance();
        if (!pb || !vision_loaded || vrt.cls_handler == Nil || vrt.cls_face_landmarks_req == Nil) {
            return false;
        }
        @autoreleasepool {
            const uint32_t max_faces = std::clamp<uint32_t>(options.max_faces, 1u, 2u);
            const bool run_full =
                tracker.ShouldRunFullFrame(frame_index) || (max_faces > 1u);
            const NormalizedRect roi = run_full
                                           ? NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f}
                                           : tracker.CurrentRoi(frame_index);

            id req = [[vrt.cls_face_landmarks_req alloc] init];
            if (!run_full) {
                SEL sel_roi = sel_registerName("setRegionOfInterest:");
                if ([req respondsToSelector:sel_roi]) {
                    const CGRect v_roi = CGRectMake(
                        roi.x_min,
                        std::clamp(1.0f - roi.y_max, 0.0f, 1.0f),
                        roi.Width(),
                        roi.Height());
                    ((void (*)(id, SEL, CGRect))objc_msgSend)(req, sel_roi, v_roi);
                }
            }

            id handler = ((id (*)(id, SEL, CVPixelBufferRef, NSDictionary*))objc_msgSend)(
                [vrt.cls_handler alloc],
                sel_registerName("initWithCVPixelBuffer:options:"),
                pb,
                @{});
            if (handler == nil) {
                COHAVORA_CML_RELEASE(req);
                return false;
            }

            NSError* err = nil;
            BOOL ok = ((BOOL (*)(id, SEL, NSArray*, NSError**))objc_msgSend)(
                handler, sel_registerName("performRequests:error:"), @[req], &err);
            COHAVORA_CML_RELEASE(handler);
            if (!ok) {
                COHAVORA_CML_RELEASE(req);
                return false;
            }

            NSArray* results = ((NSArray* (*)(id, SEL))objc_msgSend)(
                req, sel_registerName("results"));
            struct ObsItem {
                id obs;
                double area;
            };
            std::vector<ObsItem> sorted;
            for (id obs in results) {
                const CGRect bb = ((CGRect(*)(id, SEL))objc_msgSend)(
                    obs, sel_registerName("boundingBox"));
                sorted.push_back({obs, bb.size.width * bb.size.height});
            }
            std::sort(sorted.begin(), sorted.end(),
                      [](const ObsItem& a, const ObsItem& b) { return a.area > b.area; });

            for (auto& f : out_result.faces) {
                f.detected = false;
                f.points.clear();
            }

            std::array<OrientedFaceRoi, 2> next_rois{};
            std::array<float, 2> next_confs{0.0f, 0.0f};
            uint32_t valid_count = 0;
            const size_t take = std::min<size_t>(sorted.size(), static_cast<size_t>(max_faces));

            for (size_t i = 0; i < take; ++i) {
                id best_obs = sorted[i].obs;
                const CGRect v_bb = ((CGRect(*)(id, SEL))objc_msgSend)(
                    best_obs, sel_registerName("boundingBox"));
                const float conf = ((float (*)(id, SEL))objc_msgSend)(
                    best_obs, sel_registerName("confidence"));
                NSNumber* yaw_num = nil;
                SEL sel_yaw = sel_registerName("yaw");
                if ([best_obs respondsToSelector:sel_yaw]) {
                    yaw_num = ((NSNumber* (*)(id, SEL))objc_msgSend)(best_obs, sel_yaw);
                }
                const float yaw_deg = yaw_num ? (yaw_num.floatValue * 57.2957795f) : 0.0f;

                const NormalizedRect tl_bbox = FaceRoiTracker::ClampRect(NormalizedRect{
                    static_cast<float>(v_bb.origin.x),
                    static_cast<float>(1.0 - (v_bb.origin.y + v_bb.size.height)),
                    static_cast<float>(v_bb.origin.x + v_bb.size.width),
                    static_cast<float>(1.0 - v_bb.origin.y),
                });

                SingleFaceLandmarks face{};
                id landmarks = ((id (*)(id, SEL))objc_msgSend)(
                    best_obs, sel_registerName("landmarks"));
                if (landmarks != nil) {
                    PopulateFaceMesh468FromVision(landmarks, v_bb, tl_bbox, face.points);
                }
                face.detected = tl_bbox.IsValid() && !face.points.empty();
                if (!face.detected) {
                    continue;
                }
                face.confidence = conf;
                face.yaw_deg = std::clamp(yaw_deg, -85.0f, 85.0f);
                face.pitch_deg = 0.0f;
                face.roll_deg = 0.0f;
                face.face_id = static_cast<uint64_t>(i + 1u);
                face.face_bbox = tl_bbox;
                face.tracking_roi = detail::ComputeAlignedRoiFromLandmarks(
                    face.points, frame_w, frame_h, 1.45f);
                if (valid_count < 2u) {
                    out_result.faces[valid_count] = std::move(face);
                    next_rois[valid_count] = out_result.faces[valid_count].tracking_roi;
                    next_confs[valid_count] = out_result.faces[valid_count].confidence;
                    ++valid_count;
                }
            }

            COHAVORA_CML_RELEASE(req);

            out_result.face_count = valid_count;
            out_result.SyncPrimaryFromFaces();
            if (valid_count == 0) {
                out_result.tracking_roi = roi;
            }
            out_result.ran_full_frame_detection = run_full;
            out_result.used_hardware_ep =
                (options.device_preference != InferenceDevicePreference::CpuOnly);
            out_result.used_fallback_heuristic = false;

            tracker.UpdateMultiFace(frame_index, run_full, next_rois, next_confs, valid_count);
            return true;
        }
    }

    bool RunVisionFaceLandmarks(const InferenceFrameView& frame, FaceLandmarksResult& out_result) {
        CVPixelBufferRef pb = CreateBgraPixelBufferFromFrame(frame);
        if (!pb) {
            return false;
        }
        const bool ok = RunVisionFaceLandmarksOnPixelBuffer(
            pb, frame.frame_index, frame.width, frame.height, out_result);
        CVPixelBufferRelease(pb);
        return ok;
    }
};

CoreMlInferenceBackend::CoreMlInferenceBackend() : impl_(std::make_unique<Impl>()) {}
CoreMlInferenceBackend::~CoreMlInferenceBackend() { Shutdown(); }

InferenceBackendInfo CoreMlInferenceBackend::Info() const {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    InferenceBackendInfo info;
    const bool has_coreml =
        (impl_->seg_model.model != nil ||
         impl_->det_model.model != nil ||
         impl_->landmark_model.model != nil);
    info.backend_kind = (has_coreml || impl_->vision_loaded)
                            ? InferenceBackendKind::CoreMl
                            : InferenceBackendKind::Fallback;
    if (has_coreml) {
        info.activation_mode = InferenceActivationMode::RealModel;
        info.backend_name = (impl_->options.device_preference == InferenceDevicePreference::CpuOnly)
                                ? "coreml-cpu"
                                : "coreml-ane-gpu";
    } else if (impl_->vision_loaded) {
        info.activation_mode = InferenceActivationMode::PlatformVision;
        info.backend_name = "coreml-apple-vision";
    } else {
        info.activation_mode = InferenceActivationMode::HeuristicFallback;
        info.backend_name = "coreml-fallback-cpu";
    }
    info.runtime_version = impl_->os_version;
    info.runtime_library_loaded = (has_coreml || impl_->vision_loaded);
    info.hardware_accelerated =
        info.runtime_library_loaded &&
        (impl_->options.device_preference != InferenceDevicePreference::CpuOnly);
    info.segmentation_model_ready =
        (impl_->seg_model.model != nil) || impl_->vision_seg_available;
    info.face_detector_model_ready =
        (impl_->det_model.model != nil) || impl_->vision_loaded;
    info.face_landmark_model_ready =
        (impl_->landmark_model.model != nil) || impl_->vision_loaded;
    info.native_frame_inference_supported = true;
    return info;
}

bool CoreMlInferenceBackend::Initialize(
    const InferenceSessionOptions& options,
    const InferenceModelAssets& assets,
    std::string* error_out) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();

    impl_->options = options;
    impl_->tracker.Configure(
        options.full_detect_interval_frames,
        options.confidence_redetect_threshold,
        options.roi_expand_ratio,
        options.enable_roi_tracking);
    impl_->tracker.Reset();
    impl_->os_version = AppleOsVersionString();

    auto& vrt = VisionRuntime::Instance();
    impl_->vision_loaded = vrt.EnsureLoaded();
    impl_->vision_seg_available = (vrt.cls_person_seg_req != Nil);

    if (assets.segmentation_model.IsValid()) {
        impl_->seg_zero_to_one = assets.segmentation_zero_to_one;
        impl_->seg_bottom_replicate_pad = assets.segmentation_bottom_replicate_pad;
        LoadCoreMlModelFromBlob(
            assets.segmentation_model, options,
            options.seg_input_width, options.seg_input_height,
            impl_->seg_model, error_out);
    }
    if (assets.face_detector_model.IsValid()) {
        LoadCoreMlModelFromBlob(
            assets.face_detector_model, options,
            options.face_det_input_size, options.face_det_input_size,
            impl_->det_model, error_out);
    }
    if (assets.face_landmark_model.IsValid()) {
        LoadCoreMlModelFromBlob(
            assets.face_landmark_model, options,
            options.landmark_input_size, options.landmark_input_size,
            impl_->landmark_model, error_out);
    }
    return true;
}

void CoreMlInferenceBackend::Shutdown() noexcept {
    if (!impl_) return;
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
}

void CoreMlInferenceBackend::ResetTracking() noexcept {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    impl_->tracker.Reset();
}

bool CoreMlInferenceBackend::RunSegmentation(
    const InferenceFrameView& frame,
    SegmentationResult& out_result,
    std::string* error_out) {
    if (!frame.IsValid()) {
        if (error_out) *error_out = "Invalid input frame";
        return false;
    }
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    const uint64_t t0 = NowMicros();

    if (impl_->seg_model.model != nil) {
        uint32_t c = 1, h = impl_->options.seg_input_height, w = impl_->options.seg_input_width;
        auto layout = detail::TensorLayout::NCHW;
        const OrientedFaceRoi full_roi{0.5f, 0.5f, 1.0f, 1.0f, 0.0f, true};
        detail::LetterboxTransform seg_lb{};
        if (impl_->RunCoreMlModel(
                impl_->seg_model, frame, full_roi, impl_->seg_zero_to_one,
                impl_->out_float_scratch, c, h, w, layout,
                nullptr, true, &seg_lb, detail::kSegmentationMaxAspectStretch,
                impl_->seg_bottom_replicate_pad) &&
            size_t{w} * h * c <= impl_->out_float_scratch.size()) {
            detail::FinalizeSegmentationMaskOutput(
                impl_->out_float_scratch.data(), w, h, c, layout,
                seg_lb, impl_->seg_post_scratch, out_result);
            out_result.used_hardware_ep =
                (impl_->options.device_preference != InferenceDevicePreference::CpuOnly);
            out_result.used_fallback_heuristic = false;
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }
    }

    if (impl_->RunVisionSegmentation(frame, out_result)) {
        out_result.inference_time_us = NowMicros() - t0;
        return true;
    }

    detail::RunLightweightFallbackSegmentation(
        frame, impl_->options.seg_input_width, impl_->options.seg_input_height, out_result);
    out_result.inference_time_us = NowMicros() - t0;
    return true;
}

bool CoreMlInferenceBackend::RunFaceLandmarks(
    const InferenceFrameView& frame,
    FaceLandmarksResult& out_result,
    std::string* error_out) {
    if (!frame.IsValid()) {
        if (error_out) *error_out = "Invalid input frame";
        return false;
    }
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    const uint64_t t0 = NowMicros();

    if (impl_->landmark_model.model != nil) {
        const uint32_t max_faces = std::clamp<uint32_t>(impl_->options.max_faces, 1u, 2u);
        const bool run_full =
            impl_->tracker.ShouldRunFullFrame(frame.frame_index) ||
            (impl_->tracker.TrackedFaceCount() == 0);
        const OrientedFaceRoi full_roi{0.5f, 0.5f, 1.0f, 1.0f, 0.0f, true};

        std::array<OrientedFaceRoi, 2> target_rois{};
        uint32_t target_count = 0;

        if (run_full) {
            if (impl_->det_model.model != nil) {
                uint32_t dc = 0, dh = 0, dw = 0;
                auto dlayout = detail::TensorLayout::NCHW;
                detail::LetterboxTransform det_lb{};
                const bool use_letterbox = (frame.width != frame.height);
                if (impl_->RunCoreMlModel(
                        impl_->det_model, frame, full_roi, false,
                        impl_->out_float_scratch, dc, dh, dw, dlayout,
                        &impl_->multi_out_scratch, use_letterbox, &det_lb) &&
                    !impl_->multi_out_scratch.empty()) {
                    const float* reg_ptr = nullptr;
                    size_t reg_elems = 0;
                    const float* score_ptr = nullptr;
                    size_t score_elems = 0;
                    for (const auto& arr : impl_->multi_out_scratch) {
                        if (arr.size() >= 896u * 16u && !reg_ptr) {
                            reg_ptr = arr.data();
                            reg_elems = arr.size();
                        } else if (arr.size() >= 896u && arr.size() < 896u * 16u && !score_ptr) {
                            score_ptr = arr.data();
                            score_elems = arr.size();
                        }
                    }
                    if (!reg_ptr && !impl_->multi_out_scratch[0].empty()) {
                        reg_ptr = impl_->multi_out_scratch[0].data();
                        reg_elems = impl_->multi_out_scratch[0].size();
                        if (impl_->multi_out_scratch.size() > 1 && !impl_->multi_out_scratch[1].empty()) {
                            score_ptr = impl_->multi_out_scratch[1].data();
                            score_elems = impl_->multi_out_scratch[1].size();
                        }
                    }
                    const bool decoded_full_896 =
                        (reg_ptr != nullptr && reg_elems >= 896u * 16u &&
                         score_ptr != nullptr && score_elems >= 896u);

                    std::array<BlazeFaceDetection, 2> dets{};
                    uint32_t det_count = 0;
                    if (reg_ptr && detail::DecodeBlazeFaceShortRange896(
                                       reg_ptr, reg_elems, score_ptr, score_elems,
                                       frame.width, frame.height,
                                       impl_->options.confidence_redetect_threshold, 0.30f,
                                       dets, det_count)) {
                        for (uint32_t i = 0; i < det_count && target_count < max_faces; ++i) {
                            if (use_letterbox && reg_elems >= 896u * 16u &&
                                !detail::UnletterboxDetection(dets[i], det_lb, frame.width,
                                                              frame.height)) {
                                continue;
                            }
                            target_rois[target_count++] = dets[i].aligned_roi;
                        }
                    }
                    if (decoded_full_896 && target_count == 0) {
                        for (auto& f : out_result.faces) {
                            f.detected = false;
                            f.points.clear();
                        }
                        out_result.face_count = 0;
                        out_result.SyncPrimaryFromFaces();
                        out_result.tracking_roi = NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f};
                        out_result.ran_full_frame_detection = true;
                        out_result.used_hardware_ep =
                            (impl_->options.device_preference != InferenceDevicePreference::CpuOnly);
                        out_result.used_fallback_heuristic = false;
                        impl_->tracker.Reset();
                        out_result.inference_time_us = NowMicros() - t0;
                        return true;
                    }
                }
            }
            if (target_count == 0) {
                target_rois[0] = full_roi;
                target_count = 1;
            }
        } else {
            const uint32_t tracked = std::min<uint32_t>(impl_->tracker.TrackedFaceCount(), max_faces);
            for (uint32_t k = 0; k < tracked; ++k) {
                target_rois[target_count++] = impl_->tracker.CurrentOrientedRoi(frame.frame_index, k);
            }
            if (target_count == 0) {
                target_rois[0] = full_roi;
                target_count = 1;
            }
        }

        for (auto& f : out_result.faces) {
            f.detected = false;
            f.points.clear();
        }
        std::array<OrientedFaceRoi, 2> next_rois{};
        std::array<float, 2> next_confs{0.0f, 0.0f};
        uint32_t valid_count = 0;
        bool any_lm_ran = false;

        for (uint32_t k = 0; k < target_count; ++k) {
            uint32_t c = 0, h = 0, w = 0;
            auto layout = detail::TensorLayout::NCHW;
            if (!impl_->RunCoreMlModel(
                    impl_->landmark_model, frame, target_rois[k], true,
                    impl_->out_float_scratch, c, h, w, layout,
                    &impl_->multi_out_scratch) ||
                impl_->multi_out_scratch.empty()) {
                continue;
            }

            const float* lm_ptr = nullptr;
            size_t lm_elems = 0;
            size_t lm_idx = impl_->multi_out_scratch.size();
            for (size_t i = 0; i < impl_->multi_out_scratch.size(); ++i) {
                const auto& arr = impl_->multi_out_scratch[i];
                if (arr.size() >= 6u && arr.size() > lm_elems) {
                    lm_ptr = arr.data();
                    lm_elems = arr.size();
                    lm_idx = i;
                }
            }
            if (!lm_ptr) {
                continue;
            }

            any_lm_ran = true;
            SingleFaceLandmarks face{};
            detail::ParseAndUnrotateLandmarksV2(
                lm_ptr, lm_elems, impl_->landmark_model.input_width,
                impl_->landmark_model.input_height, target_rois[k],
                frame.width, frame.height, face);

            size_t preferred_conf_idx = impl_->multi_out_scratch.size();
            for (size_t i = 0; i < impl_->landmark_model.output_names.size() &&
                               i < impl_->multi_out_scratch.size(); ++i) {
                if (i == lm_idx) continue;
                NSString* out_name = impl_->landmark_model.output_names[i];
                if (out_name && ([out_name isEqualToString:@"face_flag"] ||
                                 [out_name isEqualToString:@"Identity_1"])) {
                    preferred_conf_idx = i;
                    break;
                }
            }
            if (preferred_conf_idx == impl_->multi_out_scratch.size() &&
                impl_->multi_out_scratch.size() >= 3u && lm_idx == 0u &&
                !impl_->multi_out_scratch[1].empty() &&
                impl_->multi_out_scratch[1].size() <= 4u) {
                preferred_conf_idx = 1u;
            }
            for (size_t i = 0; i < impl_->multi_out_scratch.size(); ++i) {
                if (i == lm_idx) continue;
                if (preferred_conf_idx < impl_->multi_out_scratch.size() &&
                    i != preferred_conf_idx) continue;
                const auto& arr = impl_->multi_out_scratch[i];
                if (!arr.empty() && arr.size() <= 4u) {
                    const float raw_conf = arr[0];
                    const float prob =
                        (raw_conf >= 0.0f && raw_conf <= 1.0f)
                            ? raw_conf
                            : (1.0f / (1.0f + std::exp(-std::clamp(raw_conf, -20.0f, 20.0f))));
                    face.confidence = prob;
                    face.detected =
                        face.detected && (prob >= impl_->options.confidence_redetect_threshold);
                    break;
                }
            }

            face.face_id = static_cast<uint64_t>(k + 1u);
            if (face.detected && !face.points.empty() && valid_count < 2u) {
                out_result.faces[valid_count] = std::move(face);
                next_rois[valid_count] = out_result.faces[valid_count].tracking_roi;
                next_confs[valid_count] = out_result.faces[valid_count].confidence;
                ++valid_count;
            }
        }

        if (any_lm_ran) {
            out_result.face_count = valid_count;
            out_result.SyncPrimaryFromFaces();
            if (valid_count == 0) {
                out_result.tracking_roi = target_rois[0].ToAxisAlignedRect();
            }
            out_result.ran_full_frame_detection = run_full;
            out_result.used_hardware_ep =
                (impl_->options.device_preference != InferenceDevicePreference::CpuOnly);
            out_result.used_fallback_heuristic = false;
            impl_->tracker.UpdateMultiFace(
                frame.frame_index, run_full, next_rois, next_confs, valid_count);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }
    }

    if (impl_->RunVisionFaceLandmarks(frame, out_result)) {
        out_result.inference_time_us = NowMicros() - t0;
        return true;
    }

    detail::RunLightweightFallbackLandmarks(frame, impl_->tracker, out_result);
    SyncFallbackFaceSlots(frame, out_result);
    out_result.inference_time_us = NowMicros() - t0;
    return true;
}

bool CoreMlInferenceBackend::SupportsNativeFrameKind(uint32_t frame_kind) const noexcept {
    return frame_kind == LK_NATIVE_FRAME_METAL_CVPIXELBUFFER;
}

bool CoreMlInferenceBackend::RunSegmentationNative(
    const ::lk_native_frame_descriptor& native_frame,
    SegmentationResult& out_result,
    std::string* error_out) {
    if (native_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        native_frame.frame_kind != LK_NATIVE_FRAME_METAL_CVPIXELBUFFER ||
        native_frame.native_handle == 0) {
        if (error_out) *error_out = "Invalid CVPixelBuffer descriptor";
        return false;
    }
    CVPixelBufferRef pb = reinterpret_cast<CVPixelBufferRef>(native_frame.native_handle);
    {
        std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
        const uint64_t t0 = NowMicros();
        if (impl_->seg_model.model == nil) {
            // Zero-copy Apple Vision segmentation directly on IOSurface BGRA or NV12 CVPixelBuffer.
            if (impl_->RunVisionSegmentationOnPixelBuffer(pb, out_result)) {
                out_result.inference_time_us = NowMicros() - t0;
                return true;
            }
        }
    }

    if (CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
        return false;
    }
    bool ok = false;
    {
        std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
        InferenceFrameView view{};
        const bool mapped = impl_->MapPixelBufferLocked(
            pb, native_frame.timestamp_us, ++impl_->native_frame_counter, view);
        ok = mapped && RunSegmentation(view, out_result, error_out);
    }
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    return ok;
}

bool CoreMlInferenceBackend::RunFaceLandmarksNative(
    const ::lk_native_frame_descriptor& native_frame,
    FaceLandmarksResult& out_result,
    std::string* error_out) {
    if (native_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        native_frame.frame_kind != LK_NATIVE_FRAME_METAL_CVPIXELBUFFER ||
        native_frame.native_handle == 0) {
        if (error_out) *error_out = "Invalid CVPixelBuffer descriptor";
        return false;
    }
    CVPixelBufferRef pb = reinterpret_cast<CVPixelBufferRef>(native_frame.native_handle);
    {
        std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
        const uint64_t t0 = NowMicros();
        if (impl_->landmark_model.model == nil) {
            // Zero-copy Apple Vision face landmarks directly on IOSurface BGRA or NV12 CVPixelBuffer.
            const uint32_t w = static_cast<uint32_t>(CVPixelBufferGetWidth(pb));
            const uint32_t h = static_cast<uint32_t>(CVPixelBufferGetHeight(pb));
            if (w > 0 && h > 0 &&
                impl_->RunVisionFaceLandmarksOnPixelBuffer(
                    pb, ++impl_->native_frame_counter, w, h, out_result)) {
                out_result.inference_time_us = NowMicros() - t0;
                return true;
            }
        }
    }

    if (CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
        return false;
    }
    bool ok = false;
    {
        std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
        InferenceFrameView view{};
        const bool mapped = impl_->MapPixelBufferLocked(
            pb, native_frame.timestamp_us, ++impl_->native_frame_counter, view);
        ok = mapped && RunFaceLandmarks(view, out_result, error_out);
    }
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    return ok;
}

std::unique_ptr<IInferenceBackend> CreateCoreMlInferenceBackend() {
    return std::make_unique<CoreMlInferenceBackend>();
}

std::unique_ptr<IInferenceBackend> CreatePlatformInferenceBackend() {
    return std::make_unique<CoreMlInferenceBackend>();
}

} // namespace cohavora::plugin

#endif // __APPLE__
