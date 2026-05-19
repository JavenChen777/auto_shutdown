#pragma once
#include <windows.h>
#include <functional>
#include <atomic>
#include <thread>
#include <string>
#include <vector>
#include <mutex>
#include <unordered_map>

struct NetworkAdapterInfo {
    DWORD   index;
    std::wstring category;
    std::wstring name;
    std::wstring description;
};

struct ProcessTrafficInfo {
    DWORD pid;
    std::wstring name;
    double estimatedBytesPerSecond;
    size_t connectionCount;
};

// Callback: receive bytes per second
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
    // Threshold in receive bytes/sec; duration in seconds below which we fire
    void setThreshold(double bytesPerSec, int durationSeconds);
    void setEnabled(bool enabled);
    bool isEnabled() const { return m_enabled.load(); }
    void setLockedProcess(DWORD processId, bool enableLock);
    bool isProcessLockEnabled() const { return m_lockToProcess.load(); }
    DWORD lockedProcessId() const { return m_lockedProcessId.load(); }

    void start();
    void stop();
    bool isRunning() const { return m_running.load(); }

    // Current measured receive rate
    double currentRate() const { return m_currentRate.load(); }
    // Current selected process estimated activity (0 when no lock)
    double lockedProcessRate() const { return m_lockedProcessRate.load(); }
    // Seconds we have been below the receive threshold (0 if not)
    int    secondsBelowThreshold() const { return m_belowSeconds.load(); }
    std::vector<ProcessTrafficInfo> topProcesses() const;

    void setOnTrafficUpdate(TrafficCallback cb)   { m_onTraffic = std::move(cb); }
    void setOnLowTrafficTriggered(LowTrafficCallback cb) { m_onLowTraffic = std::move(cb); }

private:
    void workerThread();
    ULONGLONG getAdapterBytes();
    std::vector<ProcessTrafficInfo> sampleTopProcesses(std::unordered_map<DWORD, ULONGLONG>& previousIoTotals);

    std::thread   m_thread;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_enabled{false};
    std::atomic<bool> m_stop{false};

    std::atomic<DWORD>  m_adapterIndex{0};
    std::atomic<double> m_thresholdBytes{10.0 * 1024}; // 10 KB/s default
    std::atomic<int>    m_durationSeconds{60};          // 60 s default
    std::atomic<bool>   m_lockToProcess{false};
    std::atomic<DWORD>  m_lockedProcessId{0};

    std::atomic<double> m_currentRate{0.0};
    std::atomic<double> m_lockedProcessRate{0.0};
    std::atomic<int>    m_belowSeconds{0};

    mutable std::mutex m_processMutex;
    std::vector<ProcessTrafficInfo> m_topProcesses;

    TrafficCallback     m_onTraffic;
    LowTrafficCallback  m_onLowTraffic;
};
