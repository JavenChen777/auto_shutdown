#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "NetworkMonitor.h"
#include <stdexcept>
#include <algorithm>
#include <cstring>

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
    MIB_IFROW row{};
    row.dwIndex = m_adapterIndex.load();
    if (GetIfEntry(&row) != NO_ERROR) return 0;
    return static_cast<ULONGLONG>(row.dwInOctets);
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
