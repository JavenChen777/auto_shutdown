#pragma once
#include <string>
#include <windows.h>

// Persisted settings stored in the registry under HKCU\Software\AutoShutdown
struct AppSettings {
    // Scheduler
    int  schedulerSeconds{0};          // last used countdown (0 = none)
    bool schedulerEnabled{false};

    // Network monitor
    bool   netMonEnabled{false};
    double netThresholdKBps{10.0};    // KB/s
    int    netDurationMinutes{1};
    DWORD  netAdapterIndex{0};
    bool   netLockProcessEnabled{false};
    DWORD  netLockedProcessId{0};

    // Action to perform
    int    action{0}; // 0=shutdown, 1=reboot, 2=sleep

    // UI
    int    language{0}; // 0=English, 1=Chinese
    bool   minimizeToTray{true};
    bool   startWithWindows{false};
};

class Settings {
public:
    Settings();
    void load();
    void save() const;

    AppSettings data;

private:
    static constexpr const wchar_t* REG_KEY = L"Software\\AutoShutdown";

    DWORD  readDword(HKEY hk, const wchar_t* name, DWORD def) const;
    void   writeDword(HKEY hk, const wchar_t* name, DWORD val) const;
    double readDouble(HKEY hk, const wchar_t* name, double def) const;
    void   writeDouble(HKEY hk, const wchar_t* name, double val) const;
};
