#include "Settings.h"
#include <cstring>

Settings::Settings() {
    load();
}

void Settings::load() {
    HKEY hk{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, KEY_READ, &hk) != ERROR_SUCCESS)
        return; // first run – use defaults

    data.schedulerSeconds = static_cast<int>(readDword(hk, L"SchedulerSeconds", 0));
    data.netMonEnabled    = readDword(hk, L"NetMonEnabled", 0) != 0;
    data.netThresholdKBps = readDouble(hk, L"NetThresholdKBps", 10.0);
    DWORD durationMinutes = readDword(hk, L"NetDurationMinutes", 0);
    if (durationMinutes == 0) {
        DWORD legacySeconds = readDword(hk, L"NetDurationSec", 60);
        durationMinutes = legacySeconds > 0 ? (legacySeconds + 59) / 60 : 1;
    }
    data.netDurationMinutes = static_cast<int>(durationMinutes);
    data.netAdapterIndex  = readDword(hk, L"NetAdapterIndex", 0);
    data.netLockProcessEnabled = readDword(hk, L"NetLockProcessEnabled", 0) != 0;
    data.netLockedProcessId = readDword(hk, L"NetLockedProcessId", 0);
    data.action           = static_cast<int>(readDword(hk, L"Action", 0));
    data.language         = static_cast<int>(readDword(hk, L"Language", 0));
    data.minimizeToTray   = readDword(hk, L"MinimizeToTray", 1) != 0;
    data.startWithWindows = readDword(hk, L"StartWithWindows", 0) != 0;

    RegCloseKey(hk);
}

void Settings::save() const {
    HKEY hk{};
    DWORD disposition{};
    RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, nullptr,
                    REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hk, &disposition);

    writeDword(hk, L"SchedulerSeconds", static_cast<DWORD>(data.schedulerSeconds));
    writeDword(hk, L"NetMonEnabled",    data.netMonEnabled ? 1u : 0u);
    writeDouble(hk, L"NetThresholdKBps", data.netThresholdKBps);
    writeDword(hk, L"NetDurationMinutes", static_cast<DWORD>(data.netDurationMinutes));
    writeDword(hk, L"NetAdapterIndex",  data.netAdapterIndex);
    writeDword(hk, L"NetLockProcessEnabled", data.netLockProcessEnabled ? 1u : 0u);
    writeDword(hk, L"NetLockedProcessId", data.netLockedProcessId);
    writeDword(hk, L"Action",           static_cast<DWORD>(data.action));
    writeDword(hk, L"Language",         static_cast<DWORD>(data.language));
    writeDword(hk, L"MinimizeToTray",   data.minimizeToTray   ? 1u : 0u);
    writeDword(hk, L"StartWithWindows", data.startWithWindows ? 1u : 0u);

    RegCloseKey(hk);
}

DWORD Settings::readDword(HKEY hk, const wchar_t* name, DWORD def) const {
    DWORD val{def}, sz{sizeof(DWORD)}, type{};
    RegQueryValueExW(hk, name, nullptr, &type,
                     reinterpret_cast<LPBYTE>(&val), &sz);
    return val;
}

void Settings::writeDword(HKEY hk, const wchar_t* name, DWORD val) const {
    RegSetValueExW(hk, name, 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&val), sizeof(DWORD));
}

double Settings::readDouble(HKEY hk, const wchar_t* name, double def) const {
    DWORD sz{sizeof(double)}, type{};
    double val{def};
    RegQueryValueExW(hk, name, nullptr, &type,
                     reinterpret_cast<LPBYTE>(&val), &sz);
    return val;
}

void Settings::writeDouble(HKEY hk, const wchar_t* name, double val) const {
    RegSetValueExW(hk, name, 0, REG_BINARY,
                   reinterpret_cast<const BYTE*>(&val), sizeof(double));
}
