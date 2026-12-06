#include "input/mouse_agent.hpp"

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

namespace ghostcore::win32 {

namespace {

void sendAbsoluteMove(int absX, int absY) noexcept {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = std::clamp(absX, 0, 65535);
    input.mi.dy = std::clamp(absY, 0, 65535);
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &input, sizeof(INPUT));
}

void currentCursorVirtualAbs(int& outAbsX, int& outAbsY) noexcept {
    POINT pt{};
    GetCursorPos(&pt);

    const int vLeft = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vTop = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vWidth = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1);
    const int vHeight = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1);

    outAbsX = std::clamp(
        static_cast<int>(std::lround((static_cast<double>(pt.x - vLeft) / vWidth) * 65535.0)),
        0,
        65535);
    outAbsY = std::clamp(
        static_cast<int>(std::lround((static_cast<double>(pt.y - vTop) / vHeight) * 65535.0)),
        0,
        65535);
}

}  // namespace

bool MouseAgent::glideTo(int absX, int absY, int durationMs) const {
    if (ghostcore_ai::is_agent_aborted()) {
        return false;
    }

    const int targetX = std::clamp(absX, 0, 65535);
    const int targetY = std::clamp(absY, 0, 65535);

    int startX = targetX;
    int startY = targetY;
    currentCursorVirtualAbs(startX, startY);

    constexpr int kSteps = 12;
    const int stepDelayMs = std::max(1, durationMs / kSteps);

    for (int step = 1; step <= kSteps; ++step) {
        if (ghostcore_ai::is_agent_aborted()) {
            return false;
        }
        const double t = static_cast<double>(step) / static_cast<double>(kSteps);
        // Smooth cubic ease-out
        const double ease = 1.0 - std::pow(1.0 - t, 3.0);
        const int x = static_cast<int>(std::lround(startX + (targetX - startX) * ease));
        const int y = static_cast<int>(std::lround(startY + (targetY - startY) * ease));

        sendAbsoluteMove(x, y);
        std::this_thread::sleep_for(std::chrono::milliseconds(stepDelayMs));
    }

    if (ghostcore_ai::is_agent_aborted()) {
        return false;
    }
    sendAbsoluteMove(targetX, targetY);
    return true;
}

bool MouseAgent::clickAt(int absX, int absY) const {
    if (!glideTo(absX, absY, 120)) {
        return false;
    }
    if (ghostcore_ai::is_agent_aborted()) {
        return false;
    }

    INPUT clicks[2]{};
    clicks[0].type = INPUT_MOUSE;
    clicks[0].mi.dx = std::clamp(absX, 0, 65535);
    clicks[0].mi.dy = std::clamp(absY, 0, 65535);
    clicks[0].mi.dwFlags =
        MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;

    clicks[1].type = INPUT_MOUSE;
    clicks[1].mi.dx = std::clamp(absX, 0, 65535);
    clicks[1].mi.dy = std::clamp(absY, 0, 65535);
    clicks[1].mi.dwFlags =
        MOUSEEVENTF_LEFTUP | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;

    SendInput(2, clicks, sizeof(INPUT));
    return true;
}

bool MouseAgent::typeAt(
    int absX,
    int absY,
    const std::string& utf8Text,
    ArmedTyper& typer,
    int cadenceMs) const {
    if (!clickAt(absX, absY)) {
        return false;
    }

    // Brief settle pause for target input box focus.
    for (int i = 0; i < 8; ++i) {
        if (ghostcore_ai::is_agent_aborted()) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    if (utf8Text.empty()) {
        return true;
    }

    typer.armUtf8(utf8Text);
    typer.triggerTyping(cadenceMs);

    while (typer.isTyping()) {
        if (ghostcore_ai::is_agent_aborted()) {
            typer.abort();
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    return !ghostcore_ai::is_agent_aborted();
}

bool MouseAgent::scrollAt(int absX, int absY, int wheelDelta) const {
    if (!glideTo(absX, absY, 120)) {
        return false;
    }
    if (ghostcore_ai::is_agent_aborted()) {
        return false;
    }

    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_WHEEL;
    input.mi.mouseData = static_cast<DWORD>(wheelDelta);
    SendInput(1, &input, sizeof(INPUT));
    return true;
}

}  // namespace ghostcore::win32
