// ============================================================================
//  overlay.cpp —— 青秋 · 关机 / 重启 悬浮窗（AImGui::RenderNative 方法）
//
//  绘制方法 = 以前青秋面板那套：
//      android::AImGui(Options{ RenderNative, autoUpdateOrientation,
//                               secure=true, skipScreenshot=true })
//      → 内部用 libgui 自建 SurfaceFlinger 悬浮层 + EGL/GLES3 + ImGui
//      → 触摸由 AImGui 自己读 evdev 并喂给 ImGui IO（MousePos / MouseDown）
//      → 这里用 ImGui::GetBackgroundDrawList() 画界面
//
//  界面沿用旧面板：米金卡片 + 金色描边 + 圆角 + 分隔线 + 居中文字
//      关机（中国红） -> reboot -p 2>/dev/null || svc power shutdown
//      重启（金色）   -> reboot    2>/dev/null || svc power reboot
//  仅 root 可用；退出：<dir>/stop.flag
// ============================================================================
#include "overlay.h"
#include "font_data.h"
#include "touch_mt.h"

#include <imgui/imgui.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace OverlayUI {

namespace {
std::string g_dir = "/data/local/tmp/qingqiu_ball";
std::string g_stopPath;
ImFont* g_font = nullptr;
TouchReaderMT g_touchMT;          // 旧青秋面板同款：evdev 多点触摸读取（整帧 SYN 解析 + 正确缩放/旋转）

// 配色（旧面板春节版）
const ImU32 kCard   = IM_COL32(255, 245, 222, 252); // 米金
const ImU32 kBorder = IM_COL32(212, 168, 90, 140);  // 金边
const ImU32 kSep    = IM_COL32(176, 132, 32, 46);   // 分隔线
const ImU32 kError  = IM_COL32(196, 18, 48, 255);   // 中国红（关机）
const ImU32 kAccent = IM_COL32(176, 132, 32, 255);  // 金（重启）

// 卡片位置（归一化，卡片中心）
float g_nx = 0.50f;
float g_ny = 0.42f;

bool  g_pressPending = false;
bool  g_dragging = false;
bool  g_moved = false;
int   g_pressRow = -1;
float g_downX = 0, g_downY = 0;
float g_startNx = 0, g_startNy = 0;   // 按下时的卡片位置（增量拖动，不跳）
float g_flash = 0.f;
int   g_flashRow = -1;

void logLine(const char* s) {
    FILE* f = fopen((g_dir + "/ball.log").c_str(), "a");
    if (!f) return;
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    fprintf(f, "[%02d:%02d:%02d] %s\n", tmv.tm_hour, tmv.tm_min, tmv.tm_sec, s);
    fclose(f);
}

bool fileExists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

void loadPos() {
    FILE* f = fopen((g_dir + "/pos.cfg").c_str(), "r");
    if (!f) return;
    float x, y;
    if (fscanf(f, "%f %f", &x, &y) == 2) {
        if (x >= 0.f && x <= 1.f && y >= 0.f && y <= 1.f) { g_nx = x; g_ny = y; }
    }
    fclose(f);
}

void savePos() {
    FILE* f = fopen((g_dir + "/pos.cfg").c_str(), "w");
    if (!f) return;
    fprintf(f, "%.4f %.4f\n", g_nx, g_ny);
    fclose(f);
}

float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

// ---- 旧面板的关机 / 重启代码 ----
void runPowerAction(int row) {
    const char* cmd = (row == 0)
        ? "sh -c 'reboot -p 2>/dev/null || svc power shutdown'"
        : "sh -c 'reboot 2>/dev/null || svc power reboot'";
    fprintf(stderr, "[overlay] 执行: %s\n", cmd);
    logLine(row == 0 ? "执行 关机: reboot -p || svc power shutdown"
                     : "执行 重启: reboot || svc power reboot");
    int rc = system(cmd);
    char buf[64];
    snprintf(buf, sizeof(buf), "退出码 %d", rc);
    logLine(buf);
}

struct Card {
    float w, h, rowH, x, y, fontPx;
};

Card layout(int W, int H) {
    float s = (float)W / 1080.f;
    if (s < 0.6f) s = 0.6f;
    Card c;
    c.w = 260.f * s;
    c.rowH = 54.f * s;
    c.h = c.rowH * 2.f;
    float cx = g_nx * (float)W;
    float cy = g_ny * (float)H;
    c.x = clampf(cx - c.w * 0.5f, 0.f, (float)W - c.w);
    c.y = clampf(cy - c.h * 0.5f, 0.f, (float)H - c.h);
    c.fontPx = 18.f * s;
    return c;
}

// 处理一个 TouchReaderMT 事件（屏幕像素坐标）
void handleEvent(const TouchReaderMT::Event& e, int W, int H) {
    Card c = layout(W, H);
    float px = (float)e.x, py = (float)e.y;
    if (e.action == 0) { // down
        if (px >= c.x && px <= c.x + c.w && py >= c.y && py <= c.y + c.h) {
            g_pressPending = true;
            g_dragging = false;
            g_moved = false;
            g_pressRow = (py < c.y + c.rowH) ? 0 : 1;
            g_downX = px; g_downY = py;
            g_startNx = g_nx; g_startNy = g_ny;
        }
    } else if (e.action == 1) { // move
        if (g_pressPending) {
            float dx = px - g_downX, dy = py - g_downY;
            if (!g_dragging && dx * dx + dy * dy > 24.f * 24.f) {
                g_dragging = true;
                g_moved = true;
                g_downX = px; g_downY = py;      // 从越过阈值的位置开始算增量
                g_startNx = g_nx; g_startNy = g_ny;
            }
            if (g_dragging) {
                g_nx = clampf(g_startNx + (px - g_downX) / (float)W, 0.f, 1.f);
                g_ny = clampf(g_startNy + (py - g_downY) / (float)H, 0.f, 1.f);
            }
        }
    } else if (e.action == 2) { // up
        if (g_pressPending) {
            if (g_dragging) {
                savePos();
            } else if (!g_moved && g_pressRow >= 0) {
                g_flash = 1.f;
                g_flashRow = g_pressRow;
                runPowerAction(g_pressRow);
            }
            g_pressPending = false;
            g_dragging = false;
            g_pressRow = -1;
        }
    }
}

// 触摸：TouchReaderMT 排空当前到达的事件（每帧最多 64 个）
void processInput(int W, int H, int theta) {
    TouchReaderMT::Event ev;
    for (int i = 0; i < 64; ++i) {
        if (g_touchMT.Poll(W, H, theta, &ev) <= 0) break;
        handleEvent(ev, W, H);
    }
}

const ImWchar* UiRanges() {
    static ImVector<ImWchar> ranges;
    if (ranges.empty()) {
        ImFontGlyphRangesBuilder b;
        b.AddText("关机重启青秋");
        b.BuildRanges(&ranges);
    }
    return ranges.Data;
}

} // namespace

bool init(const char* dir) {
    if (dir && *dir) g_dir = dir;
    mkdir(g_dir.c_str(), 0755);
    g_stopPath = g_dir + "/stop.flag";

    if (geteuid() != 0) {
        fprintf(stderr, "[overlay] 仅 root 可用（当前 uid=%d）\n", (int)geteuid());
        return false;
    }
    loadPos();

    // 中文按钮字体（内嵌子集，含 关机/重启）
    ImGuiIO& io = ImGui::GetIO();
    ImFontConfig fc;
    fc.OversampleH = 1;
    fc.OversampleV = 1;
    fc.PixelSnapH = true;
    fc.FontDataOwnedByAtlas = false;
    g_font = io.Fonts->AddFontFromMemoryTTF((void*)g_qingqiu_font, (int)g_qingqiu_font_len,
                                           48.f, &fc, UiRanges());
    if (!g_font) {
        fprintf(stderr, "[overlay] 字体加载失败，用默认字体\n");
        g_font = io.Fonts->AddFontDefault();
    }
    io.FontDefault = g_font;

    // 触摸：和旧青秋面板一样用 TouchReaderMT（不走 AImGui::ProcessInputEvent 的 ATouchEvent，
    // 那个一次只读一个 input_event，会粘手/延迟）
    if (!g_touchMT.Init())
        fprintf(stderr, "[overlay] TouchReaderMT 初始化失败: %s\n", g_touchMT.Diag().c_str());
    else
        fprintf(stderr, "[overlay] TouchReaderMT OK: %s\n", g_touchMT.DeviceNames().c_str());

    logLine("overlay init OK (AImGui RenderNative, root, TouchReaderMT)");
    return true;
}

bool stopRequested() {
    return fileExists(g_stopPath);
}

void frame(int w, int h, int theta) {
    if (w <= 0 || h <= 0) return;
    processInput(w, h, theta);

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    Card c = layout(w, h);

    // 只画一个矩形卡片（米金底，无圆角、无描边、无文字）
    dl->AddRectFilled(ImVec2(c.x, c.y), ImVec2(c.x + c.w, c.y + c.h), kCard);
}

void shutdown() {
    logLine("overlay shutdown");
}

} // namespace OverlayUI
