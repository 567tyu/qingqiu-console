# QingqiuConsole（AIDE 工程，格式同 ImguiGL · AImGui::RenderNative 悬浮窗）

只有 `jni/`。悬浮窗**绘制方法 = 以前青秋面板那套 `android::AImGui`（RenderNative）**：
libgui 自建 SurfaceFlinger 悬浮层（`secure` + `skipScreenshot` 防录屏）+ EGL/GLES3 + ImGui，
触摸由 AImGui 自己读 evdev 喂给 ImGui IO，`autoUpdateOrientation` 跟随旋转。

```
QingqiuConsole/jni/
├── Android.mk / Application.mk     # arm64-v8a, android-29, c++20, c++_static
├── src/
│   ├── main.cpp                    # root 检查 → android::AImGui(RenderNative) → BeginFrame/EndFrame
│   ├── overlay.h/.cpp              # 矩形卡片（GetBackgroundDrawList 绘制）
│   ├── touch_mt.h/.cpp             # 旧青秋面板同款 TouchReaderMT（evdev 多点触摸，整帧 SYN + 缩放/旋转）
│   ├── font_data.h/.cpp            # 内嵌字体子集（关机、重启、青秋）
│   ├── AImGui.h / ATouchEvent.h    # 原青秋面板的 AImGui 接口
│   ├── ANativeWindowCreator.h      # SurfaceFlinger 悬浮层创建
│   ├── Global.h
│   ├── common/AImGui.cc, ATouchEvent.cc（AImGui 自带触摸，本工程不用它，用 TouchReaderMT）
│   └── third_party/
│       ├── imgui/                  # imgui + imgui_impl_android + imgui_impl_opengl3
│       ├── ImGui-SharedDrawData/modules/ImGuiSharedDrawData.h
│       └── zstd/lib/               # zstd 静态库（AImGui 用）
```

## 界面与操作（仅 root）

- 米金卡片 + 金边 + 圆角 + 分隔线：
  - **关机**（中国红）→ `reboot -p 2>/dev/null || svc power shutdown`
  - **重启**（金色）→ `reboot 2>/dev/null || svc power reboot`
- 触摸走 AImGui 的 evdev → ImGui IO：按住卡片拖动（保存 `pos.cfg`），轻点执行对应按钮。
- 非 root 直接退出（返回码 4）。

## 构建 / 运行

### 用仓库里的 build.sh（推荐，带全部必须参数）

```sh
sh build.sh            # 只编译 -> libs/arm64-v8a/qingqiu_console
sh build.sh run        # 编译 + 复制到 /data/local/tmp + root 运行
sh build.sh clean      # 清理
# 指定 NDK： NDK_PATH=/path/to/ndk sh build.sh
```

build.sh 里固定写死了必须带的参数（缺一个 ndk-build 就不认这个只有 jni/ 的工程）：
- `NDK_PROJECT_PATH=.`
- `APP_BUILD_SCRIPT=jni/Android.mk`
- `NDK_APPLICATION_MK=jni/Application.mk`
- `-std=c++20` + `-fexceptions`（Android.mk 里已设）+ 链 `zstd_static`

### 手动命令

```sh
ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=jni/Android.mk NDK_APPLICATION_MK=jni/Application.mk
# 产物：libs/arm64-v8a/qingqiu_console
cp libs/arm64-v8a/qingqiu_console /data/local/tmp/ && chmod 755 /data/local/tmp/qingqiu_console
su -c '/data/local/tmp/qingqiu_console /data/local/tmp/qingqiu_ball'
# 退出：touch /data/local/tmp/qingqiu_ball/stop.flag
```
