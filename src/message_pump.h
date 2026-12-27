#pragma once

#include <Windows.h>

#include <chrono>
#include <thread>

// Pumps the thread message queue. Low-level keyboard-hook callbacks are
// delivered through the installing thread's message loop, so any wait that
// follows SendInput must keep pumping; otherwise Swaply's own synthetic keys
// (and the target application's copy/paste handling) are not dispatched.
inline void pump_thread_messages() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

inline void pump_thread_messages_for(unsigned milliseconds) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    do {
        pump_thread_messages();
        if (std::chrono::steady_clock::now() >= deadline) {
            break;
        }
        Sleep(2);
    } while (true);
}
