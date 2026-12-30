// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <qt_windows.h>
#include <algorithm>

namespace Limusic::Shortcuts {
inline bool onScreen(const RECT &bar, const RECT &screen) {
    RECT visible{};
    if (!IntersectRect(&visible, &bar, &screen)) return false;
    const auto width = bar.right - bar.left;
    const auto height = bar.bottom - bar.top;
    const auto thickness = std::min(width, height);
    const auto shown = width > height ? visible.bottom - visible.top : visible.right - visible.left;
    return shown >= 8 && shown * 4 >= thickness * 3;
}

// Read only the taskbar bounds. The hidden activation strip can still be visible.
inline bool taskbarVisible() {
    const auto bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!bar || !IsWindowVisible(bar)) return false;
    RECT rect{};
    MONITORINFO screen{};
    screen.cbSize = sizeof(screen);
    if (!GetWindowRect(bar, &rect) ||
        !GetMonitorInfoW(MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST), &screen)) return true;
    return onScreen(rect, screen.rcMonitor);
}

// Wait for the slide to settle. Multiple hidden updates need only one replay.
class RevealRetry {
public:
    void arm() { m_armed = true; m_visible = false; }
    bool ready(bool visible) {
        const bool fire = m_armed && visible && m_visible;
        if (fire) m_armed = false;
        m_visible = visible;
        return fire;
    }
private:
    bool m_armed = false;
    bool m_visible = false;
};
} // namespace Limusic::Shortcuts
