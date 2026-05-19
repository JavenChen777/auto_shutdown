#include "NetworkMonitor.h"
#include <iphlpapi.h>
#include <stdexcept>
#include <algorithm>

#pragma comment(lib, "iphlpapi.lib")

NetworkMonitor::NetworkMonitor() = default;

NetworkMonitor::~NetworkMonitor() {
    stop();
}

// ---------------------------------------------------------------------------
// Enumerate network adapters via GetIfTable2
// ---------------------------------------------------------------------------
std::vector<NetworkAdapterInfo> NetworkMonitor::enumerateAdapters() {
    std::vector<NetworkAdapterInfo> result;

    ULONG size = 0;
    if (GetIfTable(nullptr, &size, FALSE) != ERROR_INSUFFICIENT_BUFFER) {
        return result;
    }

    std::vector<BYTE> buffer(size);
    auto* table = reinterpret_cast<MIB_IFTABLE*>(buffer.data());
    if (GetIfTable(table, &size, FALSE) != NO_ERROR) {
        return result;
    }

    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const auto& row = table->table[i];
        if (row.dwType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        if (row.dwType == IF_TYPE_TUNNEL) continue;
        if (row.dwOperStatus != IF_OPER_STATUS_OPERATIONAL) continue;

        NetworkAdapterInfo info;
        info.index = row.dwIndex;
        info.name = row.wszName[0] != L'\0' ? std::wstring(row.wszName) : L"Adapter";

        if (row.bDescrLen > 0) {
            int count = MultiByteToWideChar(CP_ACP, 0,
                reinterpret_cast<const char*>(row.bDescr),
                static_cast<int>(row.bDescrLen), nullptr, 0);
            if (count > 0) {
                std::wstring converted(static_cast<size_t>(count), L'\0');
                MultiByteToWideChar(CP_ACP, 0,
                    reinterpret_cast<const char*>(row.bDescr),
                    static_cast<int>(row.bDescrLen), converted.data(), count);
                info.description = std::move(converted);
            }
        }
        result.push_back(std::move(info));
    }

    return result;
}

void NetworkMonitor::setAdapterIndex(DWORD idx) {
    m_adapterIndex.store(idx);
}

void NetworkMonitor::setThreshold(double bytesPerSec, int durationSeconds) {
    m_thresholdBytes.store(bytesPerSec);
    m_durationSeconds.store(durationSeconds);
}

void NetworkMonitor::setEnabled(bool enabled) {
    m_enabled.store(enabled);
    if (!enabled) m_belowSeconds.store(0);
}

void NetworkMonitor::start() {
    if (m_running.load()) stop();
    m_stop.store(false);
    m_running.store(true);
    m_thread = std::thread([this]() { workerThread(); });
}

void NetworkMonitor::stop() {
    m_stop.store(true);
    m_running.store(false);
    if (m_thread.joinable()) m_thread.join();
}

// ---------------------------------------------------------------------------
// Get total bytes (in + out) for the selected adapter
// ---------------------------------------------------------------------------
ULONGLONG NetworkMonitor::getAdapterBytes() {
    MIB_IFROW row{};
    row.dwIndex = m_adapterIndex.load();
    if (GetIfEntry(&row) != NO_ERROR) return 0;
    return static_cast<ULONGLONG>(row.dwInOctets) + static_cast<ULONGLONG>(row.dwOutOctets);
}

// ---------------------------------------------------------------------------
// Worker: samples every 1 s, computes rate, tracks below-threshold duration
// ---------------------------------------------------------------------------
void NetworkMonitor::workerThread() {
    ULONGLONG prev = getAdapterBytes();
    int belowCount = 0;

    while (!m_stop.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (m_stop.load()) break;

        ULONGLONG cur  = getAdapterBytes();
        double rate    = (cur >= prev) ? static_cast<double>(cur - prev) : 0.0;
        prev           = cur;

        m_currentRate.store(rate);

        if (m_onTraffic) m_onTraffic(rate);

        if (!m_enabled.load()) {
            belowCount = 0;
            m_belowSeconds.store(0);
            continue;
        }

        if (rate < m_thresholdBytes.load()) {
            ++belowCount;
        } else {
            belowCount = 0;
        }

        m_belowSeconds.store(belowCount);

        if (belowCount >= m_durationSeconds.load()) {
            belowCount = 0;
            m_belowSeconds.store(0);
            if (m_onLowTraffic) m_onLowTraffic();
        }
    }
}
