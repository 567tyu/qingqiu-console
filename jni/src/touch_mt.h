#pragma once

#include <deque>
#include <string>
#include <vector>

// 多设备 / 多点触摸读取。只处理主指，输出屏幕像素坐标。
class TouchReaderMT
{
public:
    struct Event
    {
        int action; // 0=down 1=move 2=up
        int x;
        int y;
    };

    TouchReaderMT() = default;
    ~TouchReaderMT();

    bool Init();
    // 非阻塞：排空当前已到达的事件。返回 1 表示写入了 out，0 表示暂无事件。
    int Poll(int screenWidth, int screenHeight, int theta, Event *out);
    const std::string &DeviceNames() const { return m_names; }
    const std::string &Diag() const { return m_diag; }
    bool IsDown() const { return m_activeDev >= 0; }

private:
    struct Dev
    {
        int fd = -1;
        std::string path;
        std::string name;
        int score = 0;
        bool hasMt = false;
        bool hasLegacy = false;
        bool sawTracking = false;
        bool sawBtn = false;
        bool useLegacy = false;
        int xMin = 0, xMax = 1, yMin = 0, yMax = 1;
        int rawX = 0, rawY = 0;
        int slot = 0;
        int primarySlot = -1;
        bool down = false;
        bool pendingDown = false;
        bool pendingUp = false;
        bool moved = false;
        int errorCount = 0;
    };

    std::vector<Dev> m_devs;
    std::deque<Event> m_queue;
    int m_inotify = -1;
    int m_activeDev = -1;
    long long m_lastQuery = 0;
    int m_rounds = 8;
    int m_bufEvents = 64;
    std::string m_names;
    std::string m_diag;

    bool AddDevice(const char *path);
    void Scan();
    void RefreshNames();
    void MapToScreen(const Dev &d, int w, int h, int theta, int *x, int *y) const;
    void Emit(Dev &d, int action, int w, int h, int theta);
    void HandleEvent(Dev &d, const struct input_event &ev, int w, int h, int theta);
    bool QueryDown(Dev &d);
    void ResetState();
    void CloseAll();
};
