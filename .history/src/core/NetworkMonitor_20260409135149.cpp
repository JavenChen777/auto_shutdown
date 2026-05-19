#include "NetworkMonitor.h"
#include <iphlpapi.h>
#include <netioapi.h>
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

    PMIB_IF_TABLE2 pTable{};
    if (GetIfTable2(&pTable) != NO_ERROR) return result;

    for (ULONG i = 0; i < pTable->NumEntries; ++i) {
        const auto& row = pTable->Table[i];
        // Skip loopback and tunnel adapters
        if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        if (row.Type == IF_TYPE_TUNNEL)            continue;
        if (row.OperStatus != IfOperStatusUp)      continue;

        NetworkAdapterInfo info;
        info.index       = row.InterfaceIndex;
        info.name        = row.Alias;          // friendly name
        info.description = row.Description;
        result.push_back(std::move(info));
    }

    FreeMibTable(pTable);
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
    MIB_IF_ROW2 row{};
    row.InterfaceIndex = m_adapterIndex.load();
    if (GetIfEntry2(&row) != NO_ERROR) return 0;
    return row.InOctets + row.OutOctets;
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
