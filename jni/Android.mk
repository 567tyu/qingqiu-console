LOCAL_PATH := $(call my-dir)

# ---------------- zstd（AImGui 帧数据压缩用，静态库） ----------------
include $(CLEAR_VARS)
LOCAL_MODULE := zstd_static
LOCAL_C_INCLUDES := $(LOCAL_PATH)/src/third_party/zstd/lib
LOCAL_SRC_FILES := src/third_party/zstd/lib/common/debug.c src/third_party/zstd/lib/common/entropy_common.c src/third_party/zstd/lib/common/error_private.c src/third_party/zstd/lib/common/fse_decompress.c src/third_party/zstd/lib/common/pool.c src/third_party/zstd/lib/common/threading.c src/third_party/zstd/lib/common/xxhash.c src/third_party/zstd/lib/common/zstd_common.c src/third_party/zstd/lib/compress/fse_compress.c src/third_party/zstd/lib/compress/hist.c src/third_party/zstd/lib/compress/huf_compress.c src/third_party/zstd/lib/compress/zstd_compress.c src/third_party/zstd/lib/compress/zstd_compress_literals.c src/third_party/zstd/lib/compress/zstd_compress_sequences.c src/third_party/zstd/lib/compress/zstd_compress_superblock.c src/third_party/zstd/lib/compress/zstd_double_fast.c src/third_party/zstd/lib/compress/zstd_fast.c src/third_party/zstd/lib/compress/zstd_lazy.c src/third_party/zstd/lib/compress/zstd_ldm.c src/third_party/zstd/lib/compress/zstd_opt.c src/third_party/zstd/lib/compress/zstd_preSplit.c src/third_party/zstd/lib/compress/zstdmt_compress.c src/third_party/zstd/lib/decompress/huf_decompress.c src/third_party/zstd/lib/decompress/zstd_ddict.c src/third_party/zstd/lib/decompress/zstd_decompress.c src/third_party/zstd/lib/decompress/zstd_decompress_block.c
LOCAL_CFLAGS := -O2 -DZSTD_LEGACY_SUPPORT=0 -DZSTD_DISABLE_ASM
include $(BUILD_STATIC_LIBRARY)

# ---------------- 青秋 · 关机/重启 悬浮窗（AImGui RenderNative） ----------------
include $(CLEAR_VARS)
LOCAL_MODULE := qingqiu_console

LOCAL_CPPFLAGS := -std=c++20
LOCAL_CPPFLAGS += -O2
LOCAL_CPPFLAGS += -fno-rtti
LOCAL_CPPFLAGS += -fexceptions
LOCAL_CPPFLAGS += -fvisibility=hidden
LOCAL_CPPFLAGS += -ffunction-sections -fdata-sections
LOCAL_CPPFLAGS += -Wno-c++20-designator -Wno-c++11-narrowing

LOCAL_C_INCLUDES += $(LOCAL_PATH)/src
LOCAL_C_INCLUDES += $(LOCAL_PATH)/src/common
LOCAL_C_INCLUDES += $(LOCAL_PATH)/src/third_party
LOCAL_C_INCLUDES += $(LOCAL_PATH)/src/third_party/imgui
LOCAL_C_INCLUDES += $(LOCAL_PATH)/src/third_party/imgui/backends
LOCAL_C_INCLUDES += $(LOCAL_PATH)/src/third_party/zstd/lib

# 自己写的部分：入口 + 关机/重启界面 + 内嵌字体
LOCAL_SRC_FILES := src/main.cpp
LOCAL_SRC_FILES += src/overlay.cpp
LOCAL_SRC_FILES += src/touch_mt.cpp
LOCAL_SRC_FILES += src/font_data.cpp
# AImGui（SurfaceFlinger 层 + EGL + evdev 触摸）
LOCAL_SRC_FILES += src/common/AImGui.cc
LOCAL_SRC_FILES += src/common/ATouchEvent.cc
# ImGui
LOCAL_SRC_FILES += src/third_party/imgui/imgui.cpp
LOCAL_SRC_FILES += src/third_party/imgui/imgui_draw.cpp
LOCAL_SRC_FILES += src/third_party/imgui/imgui_tables.cpp
LOCAL_SRC_FILES += src/third_party/imgui/imgui_widgets.cpp
LOCAL_SRC_FILES += src/third_party/imgui/backends/imgui_impl_android.cpp
LOCAL_SRC_FILES += src/third_party/imgui/backends/imgui_impl_opengl3.cpp

LOCAL_STATIC_LIBRARIES := zstd_static
LOCAL_LDLIBS := -llog -landroid -lEGL -lGLESv3 -ldl
LOCAL_LDFLAGS := -Wl,--gc-sections

include $(BUILD_EXECUTABLE)
