#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "NetworkMonitor.h"
#include <stdexcept>
#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <sstream>
#include <iomanip>

namespace {
std::wstring classifyAdapter(ULONG ifType) {
    switch (ifType) {
    case IF_TYPE_ETHERNET_CSMACD:
    case IF_TYPE_IEEE1394:
        return L"Wired";
    case IF_TYPE_IEEE80211:
        return L"Wireless";
    case IF_TYPE_SOFTWARE_LOOPBACK:
        return L"Loopback";
    case IF_TYPE_TUNNEL:
        return L"Tunnel";
    default:
        return L"Other";
    }
}

std::wstring narrowToWide(const char* text) {
    if (text == nullptr || text[0] == '\0') {
        return L"";
    }

    int required = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
    if (required <= 1) {
        return L"";
    }

    std::wstring result(static_cast<size_t>(required - 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text, -1, result.data(), required);
    return result;
}

std::wstring narrowToWide(const wchar_t* text) {
    if (text == nullptr || text[0] == L'\0') {
        return L"";
    }
    return std::wstring(text);
}

bool queryTcpTable(ULONG family, TCP_TABLE_CLASS tableClass, std::vector<BYTE>& buffer) {
    ULONG size = 0;
    DWORD status = GetExtendedTcpTable(nullptr, &size, FALSE, family, tableClass, 0);
    if (status != ERROR_INSUFFICIENT_BUFFER) {
        return false;
    }

    buffer.resize(size);
    status = GetExtendedTcpTable(buffer.data(), &size, FALSE, family, tableClass, 0);
    return status == NO_ERROR;
}

bool queryUdpTable(ULONG family, UDP_TABLE_CLASS tableClass, std::vector<BYTE>& buffer) {
    ULONG size = 0;
    DWORD status = GetExtendedUdpTable(nullptr, &size, FALSE, family, tableClass, 0);
    if (status != ERROR_INSUFFICIENT_BUFFER) {
        return false;
    }

    buffer.resize(size);
    status = GetExtendedUdpTable(buffer.data(), &size, FALSE, family, tableClass, 0);
    return status == NO_ERROR;
}

std::wstring processNameFromPid(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) {
        return L"PID " + std::to_wstring(pid);
    }

    wchar_t pathBuffer[MAX_PATH]{};
    DWORD pathLen = static_cast<DWORD>(std::size(pathBuffer));
    std::wstring displayName;
    if (QueryFullProcessImageNameW(process, 0, pathBuffer, &pathLen) && pathLen > 0) {
        std::wstring fullPath(pathBuffer, pathLen);
        size_t slash = fullPath.find_last_of(L"\\/");
        displayName = slash == std::wstring::npos ? fullPath : fullPath.substr(slash + 1);
    }
    CloseHandle(process);

    if (displayName.empty()) {
        return L"PID " + std::to_wstring(pid);
    }
    return displayName;
}
}

#pragma comment(lib, "iphlpapi.lib")

NetworkMonitor::NetworkMonitor() = default;

NetworkMonitor::~NetworkMonitor() {
    stop();
}

// ---------------------------------------------------------------------------
// Enumerate adapters using Windows friendly names from GetAdaptersAddresses.
// ---------------------------------------------------------------------------
std::vector<NetworkAdapterInfo> NetworkMonitor::enumerateAdapters() {
    std::vector<NetworkAdapterInfo> result;

    ULONG size = 0;
    ULONG flags = GAA_FLAG_INCLUDE_PREFIX;
    DWORD status = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, nullptr, &size);
    if (status != ERROR_BUFFER_OVERFLOW) {
        return result;
    }

    std::vector<BYTE> buffer(size);
    auto* addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    status = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, addresses, &size);
    if (status != NO_ERROR) {
        return result;
    }

    for (auto* adapter = addresses; adapter != nullptr; adapter = adapter->Next) {
        if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        if (adapter->IfType == IF_TYPE_TUNNEL) continue;
        if (adapter->OperStatus == IfOperStatusNotPresent) continue;
        if (adapter->OperStatus == IfOperStatusLowerLayerDown) continue;
        if (adapter->IfIndex == 0) continue;

        NetworkAdapterInfo info;
        info.index = adapter->IfIndex;
        info.category = classifyAdapter(adapter->IfType);
        info.name = (adapter->FriendlyName && adapter->FriendlyName[0] != L'\0')
            ? std::wstring(adapter->FriendlyName)
            : L"Adapter";
        info.description = narrowToWide(adapter->Description);
        result.push_back(std::move(info));
    }

    std::sort(result.begin(), result.end(), [](const NetworkAdapterInfo& left, const NetworkAdapterInfo& right) {
        if (left.category != right.category) {
            return left.category < right.category;
        }
        return left.name < right.name;
    });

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

void NetworkMonitor::setLockedProcess(DWORD processId, bool enableLock) {
    m_lockedProcessId.store(processId);
    m_lockToProcess.store(enableLock && processId != 0);
    if (!m_lockToProcess.load()) {
        m_lockedProcessRate.store(0.0);
    }
}

std::vector<ProcessTrafficInfo> NetworkMonitor::topProcesses() const {
    std::lock_guard<std::mutex> lock(m_processMutex);
    return m_topProcesses;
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
// Get received bytes for the selected adapter
// ---------------------------------------------------------------------------
ULONGLONG NetworkMonitor::getAdapterBytes() {
    MIB_IF_ROW2 row{};
    row.InterfaceIndex = m_adapterIndex.load();
    if (GetIfEntry2(&row) != NO_ERROR) return 0;
    return static_cast<ULONGLONG>(row.InOctets);
}

// ---------------------------------------------------------------------------
// Worker: samples every 1 s, computes rate, tracks below-threshold duration
// ---------------------------------------------------------------------------
void NetworkMonitor::workerThread() {
    try {
    ULONGLONG prev = getAdapterBytes();
    int belowCount = 0;
    std::unordered_map<DWORD, ULONGLONG> previousIoTotals;

    while (!m_stop.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (m_stop.load()) break;

        ULONGLONG cur  = getAdapterBytes();
        double adapterRate = (cur >= prev) ? static_cast<double>(cur - prev) : 0.0;
        prev           = cur;

        auto top = sampleTopProcesses(previousIoTotals);
        {
            std::lock_guard<std::mutex> lock(m_processMutex);
            m_topProcesses = top;
        }

        double monitoredRate = adapterRate;
        double selectedProcessRate = 0.0;
        if (m_lockToProcess.load()) {
            const DWORD lockedPid = m_lockedProcessId.load();
            auto it = std::find_if(top.begin(), top.end(), [lockedPid](const ProcessTrafficInfo& info) {
                return info.pid == lockedPid;
            });
            if (it != top.end()) {
                selectedProcessRate = it->estimatedBytesPerSecond;
                monitoredRate = selectedProcessRate;
            } else {
                monitoredRate = 0.0;
            }
        }

        m_lockedProcessRate.store(selectedProcessRate);
        m_currentRate.store(monitoredRate);

        if (m_onTraffic) m_onTraffic(monitoredRate);

        if (!m_enabled.load()) {
            belowCount = 0;
            m_belowSeconds.store(0);
            continue;
        }

        if (monitoredRate < m_thresholdBytes.load()) {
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
    } catch (...) {
        // Prevent std::terminate from killing the process if an unexpected
        // exception occurs; the thread exits cleanly instead.
    }
}

std::vector<ProcessTrafficInfo> NetworkMonitor::sampleTopProcesses(std::unordered_map<DWORD, ULONGLONG>& previousIoTotals) {
    std::unordered_map<DWORD, size_t> connectionCounts;

    std::vector<BYTE> table;
    if (queryTcpTable(AF_INET, TCP_TABLE_OWNER_PID_ALL, table)) {
        auto* tcp4 = reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(table.data());
        for (DWORD i = 0; i < tcp4->dwNumEntries; ++i) {
            connectionCounts[tcp4->table[i].dwOwningPid]++;
        }
    }
    if (queryTcpTable(AF_INET6, TCP_TABLE_OWNER_PID_ALL, table)) {
        auto* tcp6 = reinterpret_cast<MIB_TCP6TABLE_OWNER_PID*>(table.data());
        for (DWORD i = 0; i < tcp6->dwNumEntries; ++i) {
            connectionCounts[tcp6->table[i].dwOwningPid]++;
        }
    }
    if (queryUdpTable(AF_INET, UDP_TABLE_OWNER_PID, table)) {
        auto* udp4 = reinterpret_cast<MIB_UDPTABLE_OWNER_PID*>(table.data());
        for (DWORD i = 0; i < udp4->dwNumEntries; ++i) {
            connectionCounts[udp4->table[i].dwOwningPid]++;
        }
    }
    if (queryUdpTable(AF_INET6, UDP_TABLE_OWNER_PID, table)) {
        auto* udp6 = reinterpret_cast<MIB_UDP6TABLE_OWNER_PID*>(table.data());
        for (DWORD i = 0; i < udp6->dwNumEntries; ++i) {
            connectionCounts[udp6->table[i].dwOwningPid]++;
        }
    }

    std::unordered_set<DWORD> activePids;
    std::vector<ProcessTrafficInfo> snapshot;
    snapshot.reserve(connectionCounts.size());

    for (const auto& entry : connectionCounts) {
        DWORD pid = entry.first;
        if (pid == 0) {
            continue;
        }

        activePids.insert(pid);

        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) {
            continue;
        }

        IO_COUNTERS io{};
        if (!GetProcessIoCounters(process, &io)) {
            CloseHandle(process);
            continue;
        }
        CloseHandle(process);

        ULONGLONG total = static_cast<ULONGLONG>(io.ReadTransferCount) +
                          static_cast<ULONGLONG>(io.WriteTransferCount);

        double delta = 0.0;
        auto previous = previousIoTotals.find(pid);
        if (previous != previousIoTotals.end() && total >= previous->second) {
            delta = static_cast<double>(total - previous->second);
        }
        previousIoTotals[pid] = total;

        ProcessTrafficInfo info{};
        info.pid = pid;
        info.connectionCount = entry.second;
        info.estimatedBytesPerSecond = delta;
        info.name = processNameFromPid(pid);
        snapshot.push_back(std::move(info));
    }

    for (auto it = previousIoTotals.begin(); it != previousIoTotals.end();) {
        if (activePids.find(it->first) == activePids.end()) {
            it = previousIoTotals.erase(it);
        } else {
            ++it;
        }
    }

    std::sort(snapshot.begin(), snapshot.end(), [](const ProcessTrafficInfo& left, const ProcessTrafficInfo& right) {
        if (left.estimatedBytesPerSecond != right.estimatedBytesPerSecond) {
            return left.estimatedBytesPerSecond > right.estimatedBytesPerSecond;
        }
        if (left.connectionCount != right.connectionCount) {
            return left.connectionCount > right.connectionCount;
        }
        return left.pid < right.pid;
    });

    if (snapshot.size() > 8) {
        snapshot.resize(8);
    }
    return snapshot;
}
