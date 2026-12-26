// ============================================================
//  main.cpp —— 青秋 · 关机/重启 悬浮窗（AImGui::RenderNative 方法，仅 root）
//
//  绘制方法 = 以前青秋面板那套 android::AImGui：
//    - libgui 自建 SurfaceFlinger 悬浮层（secure + skipScreenshot 防录屏）
//    - EGL + OpenGL ES 3 + ImGui
//    - AImGui 自己读 evdev 触摸喂给 ImGui IO
//    - autoUpdateOrientation 跟随屏幕旋转重建
//
//  用法： qingqiu_console [工作目录]      （默认 /data/local/tmp/qingqiu_ball）
//  退出： <dir>/stop.flag
//  权限： 只允许 root（uid 0）
// ============================================================
#include "AImGui.h"
#include "overlay.h"

#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <time.h>

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/data/local/tmp/qingqiu_ball";
    mkdir(dir.c_str(), 0755);

    // 只允许 root 使用
    if (geteuid() != 0) {
        fprintf(stderr, "[main] 仅 root 可用（当前 uid=%d）。请用 root 终端运行。\n", (int)geteuid());
        return 4;
    }

    fprintf(stderr, "[main] ===== qingqiu power overlay (AImGui RenderNative) =====\n");

    android::AImGui::Options opt;
    opt.renderType = android::AImGui::RenderType::RenderNative;
    opt.autoUpdateOrientation = true;
    opt.secure = true;          // 防录屏：自己看得见，录屏里没有这一层
    opt.skipScreenshot = true;  // 不参与副屏/虚拟屏镜像
    android::AImGui gui(opt);
    if (!gui) {
        fprintf(stderr, "[-] 初始化失败：需要 root（创建 Surface、读触摸设备）\n");
        return 1;
    }

    if (!OverlayUI::init(dir.c_str())) {
        fprintf(stderr, "[-] OverlayUI init failed\n");
        return 2;
    }

    bool running = true;
    struct timespec last{};
    clock_gettime(CLOCK_MONOTONIC, &last);
    while (running) {
        gui.BeginFrame();
        // 触摸不用 AImGui::ProcessInputEvent（它的 ATouchEvent 一次只读一个原始事件，会粘手），
        // 改用旧青秋面板同款 TouchReaderMT，在 OverlayUI::frame 里自己 Poll

        ImGuiIO& io = ImGui::GetIO();
        if (OverlayUI::stopRequested()) {
            fprintf(stderr, "[main] 收到 stop.flag 退出\n");
            break;
        }
        OverlayUI::frame((int)io.DisplaySize.x, (int)io.DisplaySize.y, gui.Orientation());

        gui.EndFrame();

        // 限帧 60fps：原来 4ms 一帧 = 250fps，全屏透明层疯狂送帧会把 SurfaceFlinger 拖卡
        struct timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        long elapsed_us = (now.tv_sec - last.tv_sec) * 1000000L + (now.tv_nsec - last.tv_nsec) / 1000L;
        const long frame_us = 16667L;
        if (elapsed_us < frame_us) usleep((useconds_t)(frame_us - elapsed_us));
        clock_gettime(CLOCK_MONOTONIC, &last);
    }

    OverlayUI::shutdown();
    return 0;
}
