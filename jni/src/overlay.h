#pragma once

// 青秋 · 关机/重启 悬浮窗（用以前青秋面板的 AImGui::RenderNative 方法绘制）
//   AImGui 负责：libgui 建 SurfaceFlinger 悬浮层 + EGL + GLES3 + evdev 触摸喂给 ImGui IO
//   这里只负责：在 ImGui 背景 DrawList 上画「关机 / 重启」卡片并处理点击
namespace OverlayUI {
    bool init(const char* dir);          // 加载内嵌字体、读位置
    void frame(int w, int h, int theta); // 画一帧 + 处理触摸（theta = AImGui::Orientation()）
    bool stopRequested();                // <dir>/stop.flag 出现即退出
    void shutdown();
}
