// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_filter_plugin_internal.h"

#include <dlfcn.h>

namespace livekit::detail {

void* OpenSharedLibrary(const std::string& path, std::string& out_error) {
    dlerror();
    void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        const char* err = dlerror();
        out_error = err ? std::string(err) : "dlopen failed";
        return nullptr;
    }
    return handle;
}

void CloseSharedLibrary(void* handle) noexcept {
    if (handle) {
        dlclose(handle);
    }
}

void* LookupSharedSymbol(void* handle, const char* symbol_name) noexcept {
    if (!handle || !symbol_name) return nullptr;
    return dlsym(handle, symbol_name);
}

} // namespace livekit::detail
