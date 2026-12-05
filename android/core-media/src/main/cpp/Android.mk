LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := cohavora_surface_renderer
LOCAL_SRC_FILES := native_surface_renderer.cpp
LOCAL_CPPFLAGS := -std=c++17 -O2 -Wall -Wextra -fno-exceptions -fno-rtti
LOCAL_LDFLAGS += -Wl,-z,max-page-size=16384
LOCAL_LDLIBS := -landroid -lEGL -lGLESv2 -llog
include $(BUILD_SHARED_LIBRARY)
