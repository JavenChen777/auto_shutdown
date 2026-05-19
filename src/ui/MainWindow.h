#pragma once
#include <windows.h>
#include <string>
#include <memory>
#include "../core/ShutdownScheduler.h"
#include "../core/NetworkMonitor.h"
#include "../core/Settings.h"

// Resource IDs
#include "../resource.h"

class MainWindow {
public:
    MainWindow(HINSTANCE hInstance);
    ~MainWindow();

    bool create();
    int  run();

    HWND hwnd() const { return m_hwnd; }

private:
    // Window procedure (static dispatcher)
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handleMessage(UINT msg, WPARAM wp, LPARAM lp);

    // UI creation helpers
    void createControls();
    void layoutControls(int cx, int cy);
    void applyTheme();
    void ensureUiResources();
    void paintSurface(HDC hdc);
    void drawCard(HDC hdc, const RECT& rect, COLORREF accentColor);
    void drawButton(const DRAWITEMSTRUCT* drawItem);
    void drawToggleControl(const DRAWITEMSTRUCT* drawItem);
    void drawListItem(const DRAWITEMSTRUCT* drawItem);
    void toggleCheckbox(HWND control);
    void setSelectedActionControl(int controlId);
    bool isChinese() const;

    // Control update helpers
    void refreshAdapterList();
    void refreshProcessList();
    void updateSchedulerStatus(int remainingSec);
    void updateNetStatus(double rate, int belowSec);
    void onShutdownTriggered();

    // Command handlers
    void onStartScheduler();
    void onCancelScheduler();
    void onApplyNetMonitor();
    void onToggleNetMonitor(bool enable);
    void onActionChanged();
    void onSaveSettings();

    // Tray
    void addTrayIcon();
    void removeTrayIcon();
    void showBalloon(const wchar_t* title, const wchar_t* msg);
    static constexpr UINT WM_TRAYICON = WM_APP + 1;
    static constexpr UINT IDM_TRAY_RESTORE = 1001;
    static constexpr UINT IDM_TRAY_EXIT    = 1002;

    HINSTANCE  m_hInstance{};
    HWND       m_hwnd{};

    // --- Controls ---
    // Group: Scheduled shutdown
    HWND m_grpScheduler{};
    HWND m_lblHours{},   m_editHours{};
    HWND m_lblMinutes{}, m_editMinutes{};
    HWND m_lblSeconds{}, m_editSeconds{};
    HWND m_btnStart{},   m_btnCancel{};
    HWND m_lblCountdown{};

    // Group: Network monitor
    HWND m_grpNet{};
    HWND m_lblAdapter{};
    HWND m_cmbAdapter{};
    HWND m_lblThreshold{};
    HWND m_editThreshold{};
    HWND m_lblKBps{};
    HWND m_lblProcess{};
    HWND m_cmbProcess{};
    HWND m_chkLockProcess{};
    HWND m_lblDuration{};
    HWND m_editDuration{};
    HWND m_lblSec{};
    HWND m_chkNetEnable{};
    HWND m_lblNetStatus{};
    HWND m_progressNet{};

    // Group: Action
    HWND m_grpAction{};
    HWND m_radioShutdown{};
    HWND m_radioReboot{};
    HWND m_radioSleep{};

    // General
    HWND m_lblLanguage{};
    HWND m_cmbLanguage{};
    HWND m_chkMinimizeToTray{};
    HWND m_btnSave{};
    HWND m_lblStatus{};

    // Timer for UI refresh
    static constexpr UINT TIMER_UI_REFRESH = 1;
    static constexpr UINT TIMER_INTERVAL_MS = 1000;

    // Logic
    ShutdownScheduler m_scheduler;
    NetworkMonitor    m_netMonitor;
    Settings          m_settings;

    std::vector<NetworkAdapterInfo> m_adapters;

    bool m_trayAdded{false};
    NOTIFYICONDATAW m_nid{};

    HFONT m_fontUi{};
    HFONT m_fontUiBold{};
    HBRUSH m_brushWindow{};
    HBRUSH m_brushSurface{};
    HBRUSH m_brushInput{};

    RECT m_rectScheduler{};
    RECT m_rectNet{};
    RECT m_rectAction{};
    RECT m_rectStatus{};
    RECT m_rectWorkspace{};
};
