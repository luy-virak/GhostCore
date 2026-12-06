#include "input/armed_typer.hpp"

#include "ghostcore_ai/encoding.hpp"

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <random>

namespace ghostcore::win32 {

ArmedTyper::~ArmedTyper() {
    shutdown();
}

void ArmedTyper::armUtf8(std::string_view utf8) {
    const std::u16string normalized = ghostcore_ai::normalize_utf8_to_utf16_for_typing(utf8);

    std::wstring wide;
    wide.reserve(normalized.size());
    for (char16_t ch : normalized) {
        wide.push_back(static_cast<wchar_t>(ch));
    }

    std::lock_guard<std::mutex> lock(bufferMutex_);
    armedBuffer_ = std::move(wide);
}

void ArmedTyper::clear() {
    std::lock_guard<std::mutex> lock(bufferMutex_);
    if (!armedBuffer_.empty()) {
        SecureZeroMemory(armedBuffer_.data(), armedBuffer_.size() * sizeof(wchar_t));
        armedBuffer_.clear();
    }
}

void ArmedTyper::triggerTyping(int cadenceMs) {
    std::wstring textCopy;
    {
        std::lock_guard<std::mutex> lock(bufferMutex_);
        if (armedBuffer_.empty()) {
            return;
        }
        textCopy = armedBuffer_;
    }

    // Abort and join any previous typing run before starting a new one.
    abortFlag_.store(true, std::memory_order_relaxed);
    if (typingThread_.joinable()) {
        typingThread_.join();
    }

    abortFlag_.store(false, std::memory_order_relaxed);
    typing_.store(true, std::memory_order_relaxed);

    typingThread_ = std::jthread(
        [this, text = std::move(textCopy), cadenceMs](std::stop_token stopToken) {
            // Wait briefly for Ctrl/Shift modifiers from Ctrl+Shift+V to be released
            // so the target application doesn't interpret typed characters as shortcuts.
            for (int waitStep = 0; waitStep < 30; ++waitStep) {
                if (stopToken.stop_requested() || abortFlag_.load(std::memory_order_relaxed) ||
                    (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
                    typing_.store(false, std::memory_order_relaxed);
                    return;
                }
                const bool ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                const bool shiftDown = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                if (!ctrlDown && !shiftDown) {
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }

            std::mt19937 rng(std::random_device{}());
            const int minDelay = (cadenceMs > 0) ? std::max(5, cadenceMs - 15) : 0;
            const int maxDelay = (cadenceMs > 0) ? (cadenceMs + 15) : 0;
            std::uniform_int_distribution<int> delayDist(minDelay, std::max(minDelay, maxDelay));

            for (wchar_t ch : text) {
                if (stopToken.stop_requested() ||
                    abortFlag_.load(std::memory_order_relaxed) ||
                    (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
                    break;
                }

                if (ch == L'\r') {
                    continue;
                }
                if (ch == L'\n') {
                    sendReturnKey();
                } else {
                    sendUnicodeChar(ch);
                }

                if (cadenceMs > 0) {
                    if (!sleepInterruptible(delayDist(rng))) {
                        break;
                    }
                }
            }

            typing_.store(false, std::memory_order_relaxed);
        });
}

void ArmedTyper::abort() noexcept {
    abortFlag_.store(true, std::memory_order_relaxed);
}

void ArmedTyper::shutdown() noexcept {
    abortFlag_.store(true, std::memory_order_relaxed);
    if (typingThread_.joinable()) {
        typingThread_.request_stop();
        typingThread_.join();
    }
    typing_.store(false, std::memory_order_relaxed);
    clear();
}

bool ArmedTyper::hasArmedText() const {
    std::lock_guard<std::mutex> lock(bufferMutex_);
    return !armedBuffer_.empty();
}

std::size_t ArmedTyper::armedLength() const {
    std::lock_guard<std::mutex> lock(bufferMutex_);
    return armedBuffer_.size();
}

void ArmedTyper::sendUnicodeChar(wchar_t ch) noexcept {
    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = 0;
    inputs[0].ki.wScan = static_cast<WORD>(ch);
    inputs[0].ki.dwFlags = KEYEVENTF_UNICODE;

    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = 0;
    inputs[1].ki.wScan = static_cast<WORD>(ch);
    inputs[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;

    SendInput(2, inputs, sizeof(INPUT));
}

void ArmedTyper::sendReturnKey() noexcept {
    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_RETURN;
    inputs[0].ki.dwFlags = 0;

    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = VK_RETURN;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;

    SendInput(2, inputs, sizeof(INPUT));
}

bool ArmedTyper::sleepInterruptible(int totalMs) const noexcept {
    int remaining = totalMs;
    while (remaining > 0) {
        if (abortFlag_.load(std::memory_order_relaxed) ||
            (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
            return false;
        }
        const int slice = std::min(remaining, 5);
        std::this_thread::sleep_for(std::chrono::milliseconds(slice));
        remaining -= slice;
    }
    return true;
}

}  // namespace ghostcore::win32
