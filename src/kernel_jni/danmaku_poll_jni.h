#pragma once

#include "cohavora_kernel_c.h"

namespace cohavora::jni {

void CleanupDanmakuPollJniForRoom(cohavora_room* room) noexcept;

} // namespace cohavora::jni
