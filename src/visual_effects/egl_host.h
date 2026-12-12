// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "effect.h"
#include <memory>
namespace Cohavora::Effects {
using Window = std::shared_ptr<void>;
// A monotonically unique attachment id also acts as the surface generation.
int attach(Window window, int scene);
void configure(int id, int state, uint32_t surface, uint32_t accent,
               float density, int mode);
void touch(int id, float x, float y, bool active);
void detach(int id);
bool presented(int id);
} // namespace Cohavora::Effects
