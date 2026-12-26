#include "touch_mt.h"

#include <android/log.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#define TAG "CampanelTouch"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

namespace
{
    bool TestBit(const unsigned char *buf, int bit)
    {
        return buf[bit >> 3] & (1 << (bit & 7));
    }

    bool NameLooksLikeTouch(const char *name)
    {
        if (!name || !*name)
            return false;
        static const char *keys[] = {
            "touch", "ts", "tp", "goodix", "fts", "synaptics", "syn", "elan",
            "hycon", "novatek", "ilitek", "focaltech", "gt9", "atmel", "melfas",
            "stmpe", "sec_touch", "sec_touchscreen", "touchscreen", "digitizer",
            "msm_touch", "nt36", "himax"};
        std::string lower;
        for (const char *p = name; *p; ++p)
            lower.push_back((char)tolower((unsigned char)*p));
        for (const char *k : keys)
            if (lower.find(k) != std::string::npos)
                return true;
        return false;
    }

    void ReadAbsRange(int fd, int code, int *mn, int *mx)
    {
        struct input_absinfo info{};
        if (ioctl(fd, EVIOCGABS(code), &info) == 0)
        {
            *mn = info.minimum;
            *mx = info.maximum;
        }
    }

    long long NowMs()
    {
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    }
}

TouchReaderMT::~TouchReaderMT()
{
    CloseAll();
}

void TouchReaderMT::CloseAll()
{
    for (auto &d : m_devs)
        if (d.fd >= 0)
            close(d.fd);
    m_devs.clear();
    if (m_inotify >= 0)
    {
        close(m_inotify);
        m_inotify = -1;
    }
    m_queue.clear();
    m_activeDev = -1;
}

bool TouchReaderMT::AddDevice(const char *path)
{
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return false;

    unsigned char absBits[ABS_MAX / 8 + 2] = {0};
    unsigned char keyBits[KEY_MAX / 8 + 2] = {0};
    unsigned char propBits[INPUT_PROP_MAX / 8 + 2] = {0};
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits);
    ioctl(fd, EVIOCGPROP(sizeof(propBits)), propBits);

    const bool hasMt = TestBit(absBits, ABS_MT_POSITION_X) && TestBit(absBits, ABS_MT_POSITION_Y);
    const bool hasLegacy = TestBit(absBits, ABS_X) && TestBit(absBits, ABS_Y);
    const bool hasBtn = TestBit(keyBits, BTN_TOUCH) || TestBit(keyBits, BTN_TOOL_FINGER);
    const bool direct = TestBit(propBits, INPUT_PROP_DIRECT);

    if (!hasMt && !(hasLegacy && hasBtn))
    {
        close(fd);
        return false;
    }

    char name[96] = {0};
    ioctl(fd, EVIOCGNAME(sizeof(name)), name);

    int score = 0;
    if (direct) score += 200;
    if (hasMt) score += 100;
    if (hasBtn) score += 40;
    if (hasLegacy) score += 20;
    if (NameLooksLikeTouch(name)) score += 30;
    if (TestBit(keyBits, BTN_STYLUS)) score -= 10;

    char sdkProp[PROP_VALUE_MAX] = {0};
    __system_property_get("ro.build.version.sdk", sdkProp);
    const int sdk = atoi(sdkProp);
    if (!direct && !NameLooksLikeTouch(name))
        score -= sdk >= 29 ? 80 : 30;
    if (score < 30)
    {
        close(fd);
        return false;
    }

    Dev d;
    d.fd = fd;
    d.path = path;
    d.name = name[0] ? name : path;
    d.score = score;
    d.hasMt = hasMt;
    d.hasLegacy = hasLegacy;
    d.useLegacy = !hasMt;

    ReadAbsRange(fd, hasMt ? ABS_MT_POSITION_X : ABS_X, &d.xMin, &d.xMax);
    ReadAbsRange(fd, hasMt ? ABS_MT_POSITION_Y : ABS_Y, &d.yMin, &d.yMax);
    if (d.xMax <= d.xMin) d.xMax = d.xMin + 1;
    if (d.yMax <= d.yMin) d.yMax = d.yMin + 1;

    LOGI("touch candidate %s name=%s score=%d x[%d,%d] y[%d,%d] MT=%d DIRECT=%d",
         path, d.name.c_str(), score, d.xMin, d.xMax, d.yMin, d.yMax, hasMt, direct);

    m_devs.push_back(d);
    std::sort(m_devs.begin(), m_devs.end(), [](const Dev &a, const Dev &b) { return a.score > b.score; });
    return true;
}

void TouchReaderMT::Scan()
{
    DIR *dir = opendir("/dev/input");
    if (!dir)
        return;

    std::vector<std::string> seen;
    struct dirent *entry = nullptr;
    while ((entry = readdir(dir)) != nullptr)
        if (strncmp(entry->d_name, "event", 5) == 0)
            seen.push_back(std::string("/dev/input/") + entry->d_name);
    closedir(dir);

    for (size_t i = 0; i < m_devs.size();)
    {
        if (access(m_devs[i].path.c_str(), F_OK) != 0)
        {
            if (m_devs[i].fd >= 0) close(m_devs[i].fd);
            m_devs.erase(m_devs.begin() + i);
            m_activeDev = -1;
            continue;
        }
        ++i;
    }

    for (const auto &p : seen)
    {
        bool known = false;
        for (const auto &d : m_devs)
            if (d.path == p) { known = true; break; }
        if (!known)
            AddDevice(p.c_str());
    }
    RefreshNames();
}

void TouchReaderMT::RefreshNames()
{
    m_names.clear();
    for (size_t i = 0; i < m_devs.size(); ++i)
    {
        if (i >= 3) { m_names += "…"; break; }
        if (i) m_names += ", ";
        m_names += m_devs[i].name;
    }
}

bool TouchReaderMT::Init()
{
    CloseAll();
    char sdkProp[PROP_VALUE_MAX] = {0};
    __system_property_get("ro.build.version.sdk", sdkProp);
    const int sdk = atoi(sdkProp);
    if (sdk >= 31) { m_rounds = 8; m_bufEvents = 64; }
    else if (sdk <= 22) { m_rounds = 2; m_bufEvents = 32; }
    else { m_rounds = 4; m_bufEvents = 64; }

    Scan();
    if (m_inotify < 0)
    {
        m_inotify = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (m_inotify >= 0)
            inotify_add_watch(m_inotify, "/dev/input", IN_CREATE | IN_ATTRIB | IN_DELETE);
    }

    if (m_devs.empty())
    {
        // 没找到设备：把每个 event 节点的 open 结果记下来，屏幕上直接能看到原因
        m_diag = "无设备";
        DIR *d = opendir("/dev/input");
        if (!d)
        {
            m_diag = "打不开 /dev/input";
        }
        else
        {
            struct dirent *e2;
            int tried = 0;
            while ((e2 = readdir(d)) != nullptr && tried < 4)
            {
                if (strncmp(e2->d_name, "event", 5) != 0)
                    continue;
                std::string path = std::string("/dev/input/") + e2->d_name;
                int fd2 = open(path.c_str(), O_RDONLY | O_NONBLOCK);
                if (fd2 < 0)
                {
                    char buf[96];
                    snprintf(buf, sizeof(buf), "open失败(%s)", strerror(errno));
                    m_diag = buf;
                    LOGE("open %s failed: %s", path.c_str(), strerror(errno));
                    tried++;
                    continue;
                }
                close(fd2);
                char buf[96];
                snprintf(buf, sizeof(buf), "可读但无触摸节点(%s)", e2->d_name);
                m_diag = buf;
                tried++;
            }
            closedir(d);
        }
        LOGE("no touch device found: %s", m_diag.c_str());
        return false;
    }
    LOGI("touch ready: %d device(s), %s, %d reads/round", (int)m_devs.size(), m_names.c_str(), m_rounds);
    return true;
}

void TouchReaderMT::MapToScreen(const Dev &d, int w, int h, int theta, int *outX, int *outY) const
{
    const float xSpan = (float)(d.xMax - d.xMin);
    const float ySpan = (float)(d.yMax - d.yMin);
    float fx = ((float)d.rawX - d.xMin) / (xSpan > 0 ? xSpan : 1.0f);
    float fy = ((float)d.rawY - d.yMin) / (ySpan > 0 ? ySpan : 1.0f);
    fx = std::max(0.0f, std::min(1.0f, fx));
    fy = std::max(0.0f, std::min(1.0f, fy));

    float px = fx, py = fy;
    if (theta == 90 || theta == 270)
    {
        px = theta == 90 ? fy : 1.0f - fy;
        py = theta == 90 ? 1.0f - fx : fx;
    }
    else
    {
        if (theta == 180) { px = 1.0f - fx; py = 1.0f - fy; }
        const bool rawLandscape = xSpan > ySpan;
        const bool screenLandscape = w > h;
        if (rawLandscape != screenLandscape && w != h)
        {
            const float tmp = px;
            px = py;
            py = tmp;
        }
    }
    *outX = std::max(0, std::min(w - 1, (int)(px * w)));
    *outY = std::max(0, std::min(h - 1, (int)(py * h)));
}

void TouchReaderMT::Emit(Dev &d, int action, int w, int h, int theta)
{
    const int idx = (int)(&d - m_devs.data());
    if (action == 0)
    {
        if (m_activeDev >= 0 && m_activeDev != idx)
            return;
        m_activeDev = idx;
    }
    else if (action == 2 && m_activeDev != idx)
        return;

    Event e{};
    MapToScreen(d, w, h, theta, &e.x, &e.y);
    e.action = action;
    if (m_queue.size() > 256)
        m_queue.clear();
    m_queue.push_back(e);

    if (action == 2 && m_activeDev == idx)
        m_activeDev = -1;
}

void TouchReaderMT::HandleEvent(Dev &d, const struct input_event &ev, int w, int h, int theta)
{
    if (ev.type == EV_ABS)
    {
        switch (ev.code)
        {
        case ABS_MT_SLOT:
            d.slot = ev.value;
            break;
        case ABS_MT_TRACKING_ID:
            d.sawTracking = true;
            d.useLegacy = false;
            if (ev.value >= 0)
            {
                if (d.primarySlot < 0)
                {
                    d.primarySlot = d.slot;
                    // 有的驱动先报 BTN_TOUCH 再报 TRACKING_ID；后者只接管主指，不重复发 down。
                    if (!d.down)
                    {
                        d.down = true;
                        d.pendingDown = true;
                    }
                }
                else if (d.slot == d.primarySlot && !d.down)
                {
                    d.down = true;
                    d.pendingDown = true;
                }
            }
            else if (d.primarySlot < 0 || d.slot == d.primarySlot)
            {
                d.primarySlot = -1;
                if (d.down)
                {
                    d.down = false;
                    d.pendingUp = true;
                }
            }
            break;
        case ABS_MT_POSITION_X:
            if (d.primarySlot < 0 || d.slot == d.primarySlot)
            {
                d.rawX = ev.value;
                if (d.down && !d.pendingDown) d.moved = true;
            }
            break;
        case ABS_MT_POSITION_Y:
            if (d.primarySlot < 0 || d.slot == d.primarySlot)
            {
                d.rawY = ev.value;
                if (d.down && !d.pendingDown) d.moved = true;
            }
            break;
        case ABS_X:
            d.rawX = ev.value;
            if (d.down && !d.pendingDown) d.moved = true;
            break;
        case ABS_Y:
            d.rawY = ev.value;
            if (d.down && !d.pendingDown) d.moved = true;
            break;
        default:
            break;
        }
    }
    else if (ev.type == EV_KEY)
    {
        if (ev.code == BTN_TOUCH || ev.code == BTN_TOOL_FINGER)
        {
            // 以前这里遇到 MT 设备就 return，结果驱动只在 BTN_TOUCH 上发抬起时
            // 面板永远收不到 up ——「粘手」的根因。BTN_TOUCH 必须一律采信。
            d.sawBtn = true;
            if (ev.value == 1 && !d.down)
            {
                d.down = true;
                d.pendingDown = true;
            }
            else if (ev.value == 0 && d.down)
            {
                d.down = false;
                d.pendingDown = false;
                d.pendingUp = true;
            }
        }
    }
    else if (ev.type == EV_SYN)
    {
        if (ev.code == SYN_DROPPED)
        {
            if (d.down)
            {
                d.down = false;
                d.pendingDown = false;
                d.pendingUp = true;
            }
            d.primarySlot = -1;
            d.moved = false;
            return;
        }
        if (ev.code == SYN_REPORT)
        {
            if (d.pendingUp)
            {
                d.pendingUp = false;
                d.moved = false;
                Emit(d, 2, w, h, theta);
            }
            else if (d.pendingDown)
            {
                d.pendingDown = false;
                Emit(d, 0, w, h, theta);
            }
            else if (d.moved && d.down)
            {
                d.moved = false;
                Emit(d, 1, w, h, theta);
            }
        }
    }
}

// 直接向驱动要"现在到底有没有手指"，不依赖事件流。
// 事件丢了也能立刻纠正，避免面板一直以为还按着。
bool TouchReaderMT::QueryDown(Dev &d)
{
    if (d.fd < 0)
        return false;

    if (d.sawBtn)
    {
        unsigned long keyBits[(KEY_MAX / 8 / sizeof(unsigned long)) + 2] = {0};
        if (ioctl(d.fd, EVIOCGKEY(sizeof(keyBits)), keyBits) >= 0)
        {
            const unsigned long word = keyBits[BTN_TOUCH / (8 * sizeof(unsigned long))];
            return (word >> (BTN_TOUCH % (8 * sizeof(unsigned long)))) & 1UL;
        }
    }

    if (d.hasMt)
    {
        struct input_absinfo ai{};
        if (ioctl(d.fd, EVIOCGABS(ABS_MT_TRACKING_ID), &ai) >= 0)
            return ai.value >= 0;
    }
    return d.down;
}

void TouchReaderMT::ResetState()
{
    bool wasDown = false;
    for (auto &d : m_devs)
    {
        wasDown = wasDown || d.down;
        d.down = false;
        d.primarySlot = -1;
        d.pendingDown = false;
        d.pendingUp = false;
        d.moved = false;
        d.slot = 0;
    }
    m_activeDev = -1;
    m_queue.clear();
    if (wasDown)
        m_queue.push_back(Event{2, -1, -1});
}

int TouchReaderMT::Poll(int w, int h, int theta, Event *out)
{
    static long long lastInput = 0;
    const long long now = NowMs();
    if (m_activeDev >= 0 && lastInput > 0 && now - lastInput > 3000)
    {
        LOGI("touch watchdog: stuck down for 3s, forcing up");
        ResetState();
    }

    if (!m_queue.empty())
    {
        *out = m_queue.front();
        m_queue.pop_front();
        return 1;
    }
    if (m_devs.empty())
        return 0;

    const size_t n = m_devs.size();
    std::vector<struct pollfd> pfds(n + 1);
    for (size_t i = 0; i < n; ++i)
    {
        pfds[i].fd = m_devs[i].fd;
        pfds[i].events = POLLIN;
        pfds[i].revents = 0;
    }
    pfds[n].fd = m_inotify;
    pfds[n].events = POLLIN;
    pfds[n].revents = 0;

    const int pr = poll(pfds.data(), (nfds_t)pfds.size(), 0);
    if (pr <= 0)
    {
        // 没有事件不代表没变化：直接问驱动手指还在不在
        if (m_activeDev >= 0 && now - m_lastQuery > 60)
        {
            m_lastQuery = now;
            Dev &d = m_devs[m_activeDev];
            if (d.down && !QueryDown(d))
            {
                LOGI("touch: driver says released, forcing up");
                d.down = false;
                d.pendingDown = false;
                d.moved = false;
                Emit(d, 2, w, h, theta);
            }
        }
        return 0;
    }

    std::vector<input_event> buffer((size_t)m_bufEvents);
    for (size_t i = 0; i < n; ++i)
    {
        if (!(pfds[i].revents & (POLLIN | POLLERR | POLLHUP)))
            continue;
        Dev &d = m_devs[i];
        if (d.fd < 0)
        {
            d.fd = open(d.path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            continue;
        }

        for (int round = 0; round < m_rounds; ++round)
        {
            const int bytes = (int)read(d.fd, buffer.data(), buffer.size() * sizeof(input_event));
            if (bytes > 0)
            {
                d.errorCount = 0;
                lastInput = now;
                const int count = bytes / (int)sizeof(input_event);
                for (int k = 0; k < count; ++k)
                    HandleEvent(d, buffer[k], w, h, theta);
                continue;
            }
            if (bytes == 0)
                break;
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                break;

            if (++d.errorCount > 3)
            {
                d.errorCount = 0;
                if (d.down)
                {
                    d.down = false;
                    d.pendingDown = false;
                    Emit(d, 2, w, h, theta);
                }
                close(d.fd);
                d.fd = open(d.path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
                LOGI("touch device %s %s", d.path.c_str(), d.fd >= 0 ? "reopened" : "lost");
            }
            break;
        }
    }

    if (m_inotify >= 0 && (pfds[n].revents & POLLIN))
    {
        char buf[256];
        while (read(m_inotify, buf, sizeof(buf)) > 0) {}
        Scan();
    }

    if (m_queue.empty())
        return 0;
    *out = m_queue.front();
    m_queue.pop_front();
    return 1;
}
