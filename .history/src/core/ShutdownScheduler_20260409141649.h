#pragma once
#include <windows.h>
#include <functional>
#include <atomic>
#include <thread>
#include <chrono>
#include <string>

// Callback types for UI notifications
using ShutdownCallback = std::function<void()>;
using TickCallback     = std::function<void(int remainingSeconds)>;

class ShutdownScheduler {
public:
    ShutdownScheduler();
    ~ShutdownScheduler();

    // Schedule a shutdown after 'seconds' from now. Pass 0 to cancel.
    void schedule(int seconds);
    void cancel();

    bool isRunning() const { return m_running.load(); }
    int  remainingSeconds() const;

    // UI callbacks
    void setOnShutdown(ShutdownCallback cb) { m_onShutdown = std::move(cb); }
    void setOnTick(TickCallback cb)         { m_onTick = std::move(cb); }

    // Perform the actual system shutdown
    static bool doShutdown();
    static bool doReboot();
    static bool doSleep();
    static bool cancelSystemShutdown();

private:
    void workerThread(int seconds);

    std::thread        m_thread;
    std::atomic<bool>  m_running{false};
    std::atomic<bool>  m_cancel{false};
    std::atomic<int>   m_remaining{0};
    ShutdownCallback   m_onShutdown;
    TickCallback       m_onTick;
};
