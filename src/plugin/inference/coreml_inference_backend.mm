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

std::string AppleOsVersionString() {
    @autoreleasepool {
        NSString* ver = [[NSProcessInfo processInfo] operatingSystemVersionString];
        return ver ? std::string(ver.UTF8String) : std::string("apple-os");
    }
}

// Dynamic Apple Vision runtime bindings via Foundation NSBundle + NSClassFromString
// (avoids hard-linking Vision.framework in CohavoraPlugins.cmake and avoids external dlopen on iOS).
struct VisionRuntime {
    std::mutex mutex;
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
        std::lock_guard<std::mutex> lock(mutex);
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
            }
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
                }
            }
        }

        // Otherwise treat blob as raw .mlmodel protobuf bytes and compile to a temporary .mlmodelc
        if (compiled_url == nil) {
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
        }
#pragma clang diagnostic pop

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

        for (NSString* out_key in outputs.allKeys) {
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
    mutable std::mutex mutex;
    InferenceSessionOptions options{};
    FaceRoiTracker tracker{};
    bool vision_loaded = false;
    bool vision_seg_available = false;
    std::string os_version;

    CoreMlModelWrapper seg_model{};
    CoreMlModelWrapper det_model{};
    CoreMlModelWrapper landmark_model{};

    std::vector<float> float_scratch;
    std::vector<uint8_t> u8_scratch;
    std::vector<float> out_float_scratch;

    void ShutdownLocked() noexcept {
        seg_model.Reset();
        det_model.Reset();
        landmark_model.Reset();
        tracker.Reset();
        std::vector<float>{}.swap(float_scratch);
        std::vector<uint8_t>{}.swap(u8_scratch);
        std::vector<float>{}.swap(out_float_scratch);
    }

    bool RunCoreMlModel(
        CoreMlModelWrapper& wrap,
        const InferenceFrameView& frame,
        const NormalizedRect& roi,
        std::vector<float>& out_floats,
        uint32_t& out_c,
        uint32_t& out_h,
        uint32_t& out_w,
        detail::TensorLayout& out_layout,
        std::vector<float>* out_second_floats = nullptr) {
        if (wrap.model == nil || wrap.input_name == nil || wrap.output_names.empty()) {
            return false;
        }
        @autoreleasepool {
            MLFeatureValue* in_val = nil;
            if (wrap.input_is_image) {
                CVPixelBufferRef pb = CreateResizedBgraPixelBuffer(
                    frame, roi, wrap.input_width, wrap.input_height);
                if (!pb) return false;
                in_val = [MLFeatureValue featureValueWithPixelBuffer:pb];
                CVPixelBufferRelease(pb);
            } else {
                detail::CropResizeNormalizeRgbFloat(
                    frame, roi, wrap.input_width, wrap.input_height,
                    wrap.input_layout, true, float_scratch);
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
            if (out_second_floats && wrap.output_names.size() > 1) {
                MLFeatureValue* fv1 = [out_provider featureValueForName:wrap.output_names[1]];
                if (fv1 && fv1.multiArrayValue) {
                    ExtractCoreMlFloatArray(fv1.multiArrayValue, *out_second_floats);
                }
            }
            return true;
        }
    }

    bool RunVisionSegmentation(const InferenceFrameView& frame, SegmentationResult& out_result) {
        auto& vrt = VisionRuntime::Instance();
        if (!vision_loaded || !vision_seg_available || vrt.cls_handler == Nil ||
            vrt.cls_person_seg_req == Nil) {
            return false;
        }
        @autoreleasepool {
            CVPixelBufferRef pb = CreateBgraPixelBufferFromFrame(frame);
            if (!pb) {
                return false;
            }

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
            CVPixelBufferRelease(pb);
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

    bool RunVisionFaceLandmarks(const InferenceFrameView& frame, FaceLandmarksResult& out_result) {
        auto& vrt = VisionRuntime::Instance();
        if (!vision_loaded || vrt.cls_handler == Nil || vrt.cls_face_landmarks_req == Nil) {
            return false;
        }
        @autoreleasepool {
            CVPixelBufferRef pb = CreateBgraPixelBufferFromFrame(frame);
            if (!pb) {
                return false;
            }

            const bool run_full = tracker.ShouldRunFullFrame(frame.frame_index);
            const NormalizedRect roi = tracker.CurrentRoi(frame.frame_index);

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
            CVPixelBufferRelease(pb);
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
            id best_obs = nil;
            double best_area = -1.0;
            for (id obs in results) {
                const CGRect bb = ((CGRect(*)(id, SEL))objc_msgSend)(
                    obs, sel_registerName("boundingBox"));
                const double area = bb.size.width * bb.size.height;
                if (area > best_area) {
                    best_area = area;
                    best_obs = obs;
                }
            }

            if (best_obs == nil) {
                COHAVORA_CML_RELEASE(req);
                out_result.detected = false;
                out_result.confidence = 0.0f;
                out_result.points.clear();
                out_result.tracking_roi = roi;
                out_result.ran_full_frame_detection = run_full;
                out_result.used_hardware_ep =
                    (options.device_preference != InferenceDevicePreference::CpuOnly);
                out_result.used_fallback_heuristic = false;
                tracker.Update(frame.frame_index, run_full, false, 0.0f, NormalizedRect{});
                return true;
            }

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

            id landmarks = ((id (*)(id, SEL))objc_msgSend)(
                best_obs, sel_registerName("landmarks"));
            if (landmarks != nil) {
                PopulateFaceMesh468FromVision(landmarks, v_bb, tl_bbox, out_result.points);
            }

            COHAVORA_CML_RELEASE(req);

            out_result.detected = tl_bbox.IsValid() && !out_result.points.empty();
            out_result.confidence = conf;
            out_result.yaw_deg = std::clamp(yaw_deg, -85.0f, 85.0f);
            out_result.pitch_deg = 0.0f;
            out_result.roll_deg = 0.0f;
            out_result.face_bbox = tl_bbox;
            out_result.tracking_roi = roi;
            out_result.ran_full_frame_detection = run_full;
            out_result.used_hardware_ep =
                (options.device_preference != InferenceDevicePreference::CpuOnly);
            out_result.used_fallback_heuristic = false;

            tracker.Update(frame.frame_index, run_full, out_result.detected,
                           out_result.confidence, out_result.face_bbox);
            return true;
        }
    }
};

CoreMlInferenceBackend::CoreMlInferenceBackend() : impl_(std::make_unique<Impl>()) {}
CoreMlInferenceBackend::~CoreMlInferenceBackend() { Shutdown(); }

InferenceBackendInfo CoreMlInferenceBackend::Info() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    InferenceBackendInfo info;
    const bool has_coreml =
        (impl_->seg_model.model != nil || impl_->landmark_model.model != nil);
    info.backend_kind = (has_coreml || impl_->vision_loaded)
                            ? InferenceBackendKind::CoreMl
                            : InferenceBackendKind::Fallback;
    if (has_coreml) {
        info.backend_name = (impl_->options.device_preference == InferenceDevicePreference::CpuOnly)
                                ? "coreml-cpu"
                                : "coreml-ane-gpu";
    } else if (impl_->vision_loaded) {
        info.backend_name = "coreml-apple-vision";
    } else {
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
    std::lock_guard<std::mutex> lock(impl_->mutex);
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
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
}

void CoreMlInferenceBackend::ResetTracking() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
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
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const uint64_t t0 = NowMicros();

    if (impl_->seg_model.model != nil) {
        uint32_t c = 1, h = impl_->options.seg_input_height, w = impl_->options.seg_input_width;
        auto layout = detail::TensorLayout::NCHW;
        if (impl_->RunCoreMlModel(
                impl_->seg_model, frame, NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f},
                impl_->out_float_scratch, c, h, w, layout) &&
            size_t{w} * h * c <= impl_->out_float_scratch.size()) {
            detail::ConvertMaskOutputToU8(
                impl_->out_float_scratch.data(), w, h, c, layout, out_result);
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
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const uint64_t t0 = NowMicros();

    if (impl_->landmark_model.model != nil) {
        const bool run_full = impl_->tracker.ShouldRunFullFrame(frame.frame_index);
        NormalizedRect roi = impl_->tracker.CurrentRoi(frame.frame_index);
        if (run_full && impl_->det_model.model != nil) {
            uint32_t dc = 0, dh = 0, dw = 0;
            auto dlayout = detail::TensorLayout::NCHW;
            if (impl_->RunCoreMlModel(
                    impl_->det_model, frame, NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f},
                    impl_->out_float_scratch, dc, dh, dw, dlayout) &&
                impl_->out_float_scratch.size() >= 4) {
                NormalizedRect det_box{
                    impl_->out_float_scratch[0], impl_->out_float_scratch[1],
                    impl_->out_float_scratch[2], impl_->out_float_scratch[3]};
                if (det_box.IsValid()) {
                    roi = FaceRoiTracker::ExpandRect(det_box, impl_->options.roi_expand_ratio);
                }
            }
        }

        uint32_t c = 0, h = 0, w = 0;
        auto layout = detail::TensorLayout::NCHW;
        std::vector<float> conf_arr;
        if (impl_->RunCoreMlModel(
                impl_->landmark_model, frame, roi,
                impl_->out_float_scratch, c, h, w, layout, &conf_arr) &&
            impl_->out_float_scratch.size() >= 6) {
            detail::ParseLandmarkTensor(
                impl_->out_float_scratch.data(), impl_->out_float_scratch.size(), roi, out_result);
            if (!conf_arr.empty()) {
                const float raw_conf = conf_arr[0];
                const float prob = (raw_conf >= 0.0f && raw_conf <= 1.0f)
                                       ? raw_conf
                                       : (1.0f / (1.0f + std::exp(-std::clamp(raw_conf, -20.0f, 20.0f))));
                out_result.confidence = prob;
                out_result.detected =
                    out_result.detected && (prob >= impl_->options.confidence_redetect_threshold);
            }
            out_result.tracking_roi = roi;
            out_result.ran_full_frame_detection = run_full;
            out_result.used_hardware_ep =
                (impl_->options.device_preference != InferenceDevicePreference::CpuOnly);
            out_result.used_fallback_heuristic = false;
            impl_->tracker.Update(frame.frame_index, run_full, out_result.detected,
                                  out_result.confidence, out_result.face_bbox);
            out_result.inference_time_us = NowMicros() - t0;
            return true;
        }
    }

    if (impl_->RunVisionFaceLandmarks(frame, out_result)) {
        out_result.inference_time_us = NowMicros() - t0;
        return true;
    }

    detail::RunLightweightFallbackLandmarks(frame, impl_->tracker, out_result);
    out_result.inference_time_us = NowMicros() - t0;
    return true;
}

bool CoreMlInferenceBackend::SupportsNativeFrameKind(uint32_t frame_kind) const noexcept {
    return frame_kind == LK_NATIVE_FRAME_CVPIXELBUFFER;
}

bool CoreMlInferenceBackend::RunSegmentationNative(
    const ::lk_native_frame_descriptor& native_frame,
    SegmentationResult& out_result,
    std::string* error_out) {
    if (native_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        native_frame.frame_kind != LK_NATIVE_FRAME_CVPIXELBUFFER ||
        native_frame.native_handle == 0) {
        if (error_out) *error_out = "Invalid CVPixelBuffer descriptor";
        return false;
    }
    CVPixelBufferRef pb = reinterpret_cast<CVPixelBufferRef>(native_frame.native_handle);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const uint64_t t0 = NowMicros();

    // Direct zero-copy CoreML/ANE Vision inference from IOSurface-backed CVPixelBuffer.
    auto& vrt = VisionRuntime::Instance();
    if (impl_->vision_loaded && impl_->vision_seg_available &&
        vrt.cls_handler != Nil && vrt.cls_person_seg_req != Nil) {
        @autoreleasepool {
            id req = [[vrt.cls_person_seg_req alloc] init];
            SEL sel_quality = sel_registerName("setQualityLevel:");
            if ([req respondsToSelector:sel_quality]) {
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
            if (handler != nil) {
                NSError* err = nil;
                BOOL ok = ((BOOL (*)(id, SEL, NSArray*, NSError**))objc_msgSend)(
                    handler, sel_registerName("performRequests:error:"), @[req], &err);
                COHAVORA_CML_RELEASE(handler);
                if (ok) {
                    NSArray* results = ((NSArray* (*)(id, SEL))objc_msgSend)(
                        req, sel_registerName("results"));
                    id obs = results.firstObject;
                    SEL sel_pb = sel_registerName("pixelBuffer");
                    CVPixelBufferRef mask_pb =
                        (obs != nil && [obs respondsToSelector:sel_pb])
                            ? ((CVPixelBufferRef(*)(id, SEL))objc_msgSend)(obs, sel_pb)
                            : nullptr;
                    if (mask_pb &&
                        CVPixelBufferLockBaseAddress(mask_pb, kCVPixelBufferLock_ReadOnly) ==
                            kCVReturnSuccess) {
                        const uint32_t src_w = static_cast<uint32_t>(CVPixelBufferGetWidth(mask_pb));
                        const uint32_t src_h = static_cast<uint32_t>(CVPixelBufferGetHeight(mask_pb));
                        const size_t src_stride = CVPixelBufferGetBytesPerRow(mask_pb);
                        const uint8_t* src_base =
                            static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(mask_pb));
                        const uint32_t dst_w = std::max<uint32_t>(16u, impl_->options.seg_input_width);
                        const uint32_t dst_h = std::max<uint32_t>(16u, impl_->options.seg_input_height);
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
                        out_result.used_hardware_ep =
                            (impl_->options.device_preference != InferenceDevicePreference::CpuOnly);
                        out_result.used_fallback_heuristic = false;
                        out_result.inference_time_us = NowMicros() - t0;
                        return true;
                    }
                }
            }
            COHAVORA_CML_RELEASE(req);
        }
    }
    return false;
}

bool CoreMlInferenceBackend::RunFaceLandmarksNative(
    const ::lk_native_frame_descriptor& native_frame,
    FaceLandmarksResult& out_result,
    std::string* error_out) {
    if (native_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        native_frame.frame_kind != LK_NATIVE_FRAME_CVPIXELBUFFER ||
        native_frame.native_handle == 0) {
        if (error_out) *error_out = "Invalid CVPixelBuffer descriptor";
        return false;
    }
    CVPixelBufferRef pb = reinterpret_cast<CVPixelBufferRef>(native_frame.native_handle);
    if (CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
        return false;
    }
    const OSType pix_fmt = CVPixelBufferGetPixelFormatType(pb);
    InferenceFrameView view{};
    view.width = static_cast<uint32_t>(CVPixelBufferGetWidth(pb));
    view.height = static_cast<uint32_t>(CVPixelBufferGetHeight(pb));
    view.timestamp_us = native_frame.timestamp_us;
    bool mapped = false;
    if (CVPixelBufferIsPlanar(pb) && CVPixelBufferGetPlaneCount(pb) >= 2 &&
        (pix_fmt == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ||
         pix_fmt == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange)) {
        view.format = InferencePixelFormat::Nv12;
        view.data[0] = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pb, 0));
        view.data[1] = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pb, 1));
        view.stride_bytes[0] = static_cast<uint32_t>(CVPixelBufferGetBytesPerRowOfPlane(pb, 0));
        view.stride_bytes[1] = static_cast<uint32_t>(CVPixelBufferGetBytesPerRowOfPlane(pb, 1));
        mapped = (view.data[0] != nullptr && view.data[1] != nullptr);
    }
    const bool ok = mapped && RunFaceLandmarks(view, out_result, error_out);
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
