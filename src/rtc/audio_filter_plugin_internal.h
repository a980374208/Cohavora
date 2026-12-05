// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

namespace livekit::detail {

void* OpenSharedLibrary(const std::string& path, std::string& out_error);
void CloseSharedLibrary(void* handle) noexcept;
void* LookupSharedSymbol(void* handle, const char* symbol_name) noexcept;

} // namespace livekit::detail
