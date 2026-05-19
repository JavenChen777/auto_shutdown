#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <functional>
#include <atomic>
#include <thread>
#include <string>
#include <vector>

struct NetworkAdapterInfo {
    DWORD   index;
    std::wstring category;
    std::wstring name;
    std::wstring description;
};

// Callback: (bytesPerSecond)
using TrafficCallback = std::function<void(double bytesPerSecond)>;
using LowTrafficCallback = std::function<void()>;

class NetworkMonitor {
public:
    NetworkMonitor();
    ~NetworkMonitor();

    // Enumerate available adapters (call before start)
    static std::vector<NetworkAdapterInfo> enumerateAdapters();

    // Configuration
    void setAdapterIndex(DWORD adapterIndex);
    // Threshold in bytes/sec; duration in seconds below which we fire
    void setThreshold(double bytesPerSec, int durationSeconds);
    void setEnabled(bool enabled);
    bool isEnabled() const { return m_enabled.load(); }

    void start();
    void stop();
    bool isRunning() const { return m_running.load(); }

    // Current measured rate
    double currentRate() const { return m_currentRate.load(); }
    // Seconds we have been below threshold (0 if not)
    int    secondsBelowThreshold() const { return m_belowSeconds.load(); }

    void setOnTrafficUpdate(TrafficCallback cb)   { m_onTraffic = std::move(cb); }
    void setOnLowTrafficTriggered(LowTrafficCallback cb) { m_onLowTraffic = std::move(cb); }

private:
    void workerThread();
    ULONGLONG getAdapterBytes();

    std::thread   m_thread;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_enabled{false};
    std::atomic<bool> m_stop{false};

    std::atomic<DWORD>  m_adapterIndex{0};
    std::atomic<double> m_thresholdBytes{10.0 * 1024}; // 10 KB/s default
    std::atomic<int>    m_durationSeconds{60};          // 60 s default

    std::atomic<double> m_currentRate{0.0};
    std::atomic<int>    m_belowSeconds{0};

    TrafficCallback     m_onTraffic;
    LowTrafficCallback  m_onLowTraffic;
};
