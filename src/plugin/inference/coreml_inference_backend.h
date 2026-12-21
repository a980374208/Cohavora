// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <memory>
#include <string>

#include "src/plugin/inference/inference_backend.h"

namespace cohavora::plugin {

// Apple (iOS 13+ / macOS 13+) CoreML (ANE -> GPU -> CPU) + Apple Vision Inference Backend.
// - Uses MLModel with MLComputeUnitsAll when .mlmodelc / .mlmodel assets are provided via .chvpack
//   (MediaPipe V2 BlazeFace 896 + 478-pt roll-aligned FaceLandmarker + SelfieSegmenter).
// - Falls back to Apple Vision (VNGeneratePersonSegmentationRequest / VNDetectFaceLandmarksRequest)
//   with ActivationMode::PlatformVision when CoreML models are not loaded, and deterministic CPU
//   heuristics if unavailable.
// - Supports zero-copy BGRA and NV12 IOSurface CVPixelBufferRef native inference.
// - Honors shared FaceRoiTracker (first frame / every 15 frames / <0.55 confidence / multi-face).
// - Zero external dlopen on iOS (App Store Gap-5 compliant); releases all buffers via swap() on Shutdown.
class CoreMlInferenceBackend final : public IInferenceBackend {
public:
    CoreMlInferenceBackend();
    ~CoreMlInferenceBackend() override;

    CoreMlInferenceBackend(const CoreMlInferenceBackend&) = delete;
    CoreMlInferenceBackend& operator=(const CoreMlInferenceBackend&) = delete;

    [[nodiscard]] InferenceBackendInfo Info() const override;

    bool Initialize(const InferenceSessionOptions& options,
                    const InferenceModelAssets& assets,
                    std::string* error_out = nullptr) override;

    void Shutdown() noexcept override;
    void ResetTracking() noexcept override;

    bool RunSegmentation(const InferenceFrameView& frame,
                         SegmentationResult& out_result,
                         std::string* error_out = nullptr) override;

    bool RunFaceLandmarks(const InferenceFrameView& frame,
                          FaceLandmarksResult& out_result,
                          std::string* error_out = nullptr) override;

    [[nodiscard]] bool SupportsNativeFrameKind(uint32_t frame_kind) const noexcept override;

    bool RunSegmentationNative(const ::lk_native_frame_descriptor& native_frame,
                               SegmentationResult& out_result,
                               std::string* error_out = nullptr) override;

    bool RunFaceLandmarksNative(const ::lk_native_frame_descriptor& native_frame,
                                FaceLandmarksResult& out_result,
                                std::string* error_out = nullptr) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] std::unique_ptr<IInferenceBackend> CreateCoreMlInferenceBackend();

} // namespace cohavora::plugin
