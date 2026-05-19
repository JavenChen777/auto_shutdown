#include "ShutdownScheduler.h"
#include <windows.h>
#include <powrprof.h>
#include <stdexcept>

ShutdownScheduler::ShutdownScheduler() = default;

ShutdownScheduler::~ShutdownScheduler() {
    cancel();
}

void ShutdownScheduler::schedule(int seconds) {
    cancel(); // stop any existing countdown

    if (seconds <= 0) return;

    m_cancel.store(false);
    m_running.store(true);
    m_remaining.store(seconds);

    m_thread = std::thread([this, seconds]() {
        workerThread(seconds);
    });
}

void ShutdownScheduler::cancel() {
    m_cancel.store(true);
    m_running.store(false);
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

int ShutdownScheduler::remainingSeconds() const {
    return m_remaining.load();
}

void ShutdownScheduler::workerThread(int seconds) {
    try {
    for (int i = seconds; i > 0; --i) {
        if (m_cancel.load()) {
            m_running.store(false);
            return;
        }
        m_remaining.store(i);
        if (m_onTick) m_onTick(i);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    if (m_cancel.load()) {
        m_running.store(false);
        return;
    }

    m_remaining.store(0);
    m_running.store(false);

    if (m_onShutdown) m_onShutdown();
    } catch (...) {
        m_running.store(false);
    }
}

// ---------------------------------------------------------------------------
// Static helpers – acquire SeShutdownPrivilege then call ExitWindowsEx
// ---------------------------------------------------------------------------
static bool acquireShutdownPrivilege() {
    HANDLE hToken{};
    if (!OpenProcessToken(GetCurrentProcess(),
                          TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY,
                          &hToken)) {
        return false;
    }

    TOKEN_PRIVILEGES tp{};
    tp.PrivilegeCount = 1;
    if (!LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME,
                               &tp.Privileges[0].Luid)) {
        CloseHandle(hToken);
        return false;
    }
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(hToken, FALSE, &tp, 0, nullptr, nullptr);
    CloseHandle(hToken);
    return GetLastError() == ERROR_SUCCESS;
}

bool ShutdownScheduler::doShutdown() {
    acquireShutdownPrivilege();
    return ExitWindowsEx(EWX_SHUTDOWN | EWX_FORCE,
                         SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED) != 0;
}

bool ShutdownScheduler::doReboot() {
    acquireShutdownPrivilege();
    return ExitWindowsEx(EWX_REBOOT | EWX_FORCE,
                         SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED) != 0;
}

bool ShutdownScheduler::doSleep() {
    return SetSuspendState(FALSE, FALSE, FALSE) != 0;
}

bool ShutdownScheduler::cancelSystemShutdown() {
    acquireShutdownPrivilege();
    return AbortSystemShutdownW(nullptr) != 0;
}
