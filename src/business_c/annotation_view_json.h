#pragma once

#include "cohavora_business_c.h"

namespace cohavora::business_c {

// Synchronous decode callback for JNI and NAPI. Pass a std::string* as user data.
void SerializeAnnotationView(const cohavora_annotation_packet_view* view, void* ud);

} // namespace cohavora::business_c
