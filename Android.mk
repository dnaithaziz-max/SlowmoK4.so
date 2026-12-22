LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := SlowMoHUD64
LOCAL_C_INCLUDES := $(LOCAL_PATH)
LOCAL_SRC_FILES := main.cpp $(wildcard $(LOCAL_PATH)/mod/*.cpp)
LOCAL_CXXFLAGS += -O2 -std=c++17
LOCAL_LDLIBS += -llog -lEGL -lGLESv2 -ldl
include $(BUILD_SHARED_LIBRARY)
