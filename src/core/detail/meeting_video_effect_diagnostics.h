// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/video/video_effect_pipeline.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QString>

namespace OpenMeeting::mc_detail {

inline const char *VideoEffectBackendKindToString(cohavora::plugin::InferenceBackendKind kind) noexcept {
    switch (kind) {
    case cohavora::plugin::InferenceBackendKind::Ort:
        return "ort";
    case cohavora::plugin::InferenceBackendKind::LiteRt:
        return "litert";
    case cohavora::plugin::InferenceBackendKind::MindSporeLite:
        return "mslite";
    case cohavora::plugin::InferenceBackendKind::CoreMl:
        return "coreml";
    case cohavora::plugin::InferenceBackendKind::Fallback:
        return "fallback";
    case cohavora::plugin::InferenceBackendKind::Unknown:
    default:
        return "unknown";
    }
}

// Keep the automation schema independent of internal pipeline counters.
[[nodiscard]] inline QString VideoEffectDiagnosticsJson(
        const cohavora::plugin::VideoEffectPipelineDiagnostics &diag) {
    QJsonObject obj;
    obj.insert(QStringLiteral("activation_mode"),
        QString::fromUtf8(cohavora::plugin::InferenceActivationModeToString(diag.activation_mode)));
    obj.insert(QStringLiteral("backend_kind"),
        QString::fromUtf8(VideoEffectBackendKindToString(diag.backend_kind)));
    obj.insert(QStringLiteral("hardware_accelerated"), diag.hardware_accelerated);
    obj.insert(QStringLiteral("pack_downloading"), diag.pack_downloading);
    obj.insert(QStringLiteral("real_model_active"), diag.real_model_active);
    obj.insert(QStringLiteral("frames_processed"), static_cast<qint64>(diag.frames_processed));
    obj.insert(QStringLiteral("frames_effect_rendered"), static_cast<qint64>(diag.frames_effect_rendered));
    obj.insert(QStringLiteral("privacy_shield_frames"), static_cast<qint64>(diag.privacy_shield_frames));
    obj.insert(QStringLiteral("last_inference_us"), static_cast<qint64>(diag.last_inference_us));
    obj.insert(QStringLiteral("last_render_us"), static_cast<qint64>(diag.last_render_us));
    obj.insert(QStringLiteral("throttled_to_15fps"), diag.throttled_to_15fps);
    obj.insert(QStringLiteral("circuit_broken"), diag.circuit_broken);
    obj.insert(QStringLiteral("backlight_lift"), static_cast<double>(diag.backlight_lift));
    obj.insert(QStringLiteral("estimated_noise"), static_cast<double>(diag.estimated_noise));
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

} // namespace OpenMeeting::mc_detail
