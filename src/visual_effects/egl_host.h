// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "effect.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
namespace Cohavora::Effects {
enum class TonePolicy : uint8_t;
using Window = std::shared_ptr<void>;
// A monotonically unique attachment id also acts as the surface generation.
int attach(Window window, int scene);
void configure(int id, int state, uint32_t surface, uint32_t accent,
               float density, int mode);
void touch(int id, float x, float y, bool active);
void detach(int id);
bool presented(int id);
bool setCustomPackageZip(int id, const uint8_t *data, size_t size,
                         std::string &errOut, std::string *nameOut = nullptr,
                         TonePolicy *tonePolicyOut = nullptr,
                         uint32_t *bgRgbOut = nullptr,
                         float *meanLumaOut = nullptr);
bool setCustomShareCode(int id, std::string_view code, std::string &errOut,
                        std::string *nameOut = nullptr,
                        TonePolicy *tonePolicyOut = nullptr,
                        uint32_t *bgRgbOut = nullptr,
                        float *meanLumaOut = nullptr);
void clearCustomPackage(int id);
void setMobileIdlePowerSave(bool enabled);
} // namespace Cohavora::Effects
