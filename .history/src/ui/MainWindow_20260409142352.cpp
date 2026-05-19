#include "MainWindow.h"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <sstream>
#include <iomanip>

namespace {
constexpr wchar_t kWindowClass[] = L"AutoShutdownMainWindow";

constexpr int IDC_EDIT_HOURS        = 100;
constexpr int IDC_EDIT_MINUTES      = 101;
constexpr int IDC_EDIT_SECONDS      = 102;
constexpr int IDC_BTN_START         = 103;
constexpr int IDC_BTN_CANCEL        = 104;
constexpr int IDC_CMB_ADAPTER       = 105;
constexpr int IDC_EDIT_THRESHOLD    = 106;
constexpr int IDC_EDIT_DURATION     = 107;
constexpr int IDC_CHK_NET_ENABLE    = 108;
constexpr int IDC_RADIO_SHUTDOWN    = 109;
constexpr int IDC_RADIO_REBOOT      = 110;
constexpr int IDC_RADIO_SLEEP       = 111;
constexpr int IDC_CHK_TRAY          = 112;
constexpr int IDC_BTN_SAVE          = 113;
constexpr int IDC_CMB_LANGUAGE      = 114;
constexpr int IDC_LBL_STATUS        = 115;

constexpr UINT WM_APP_EXECUTE_ACTION = WM_APP + 2;

constexpr int kSecondsPerMinute = 60;

std::wstring localizedAdapterCategory(const std::wstring& category, bool zh) {
    if (!zh) {
        return category;
    }

    if (category == L"Wired") return L"有线网卡";
    if (category == L"Wireless") return L"无线网卡";
    if (category == L"Loopback") return L"环回网卡";
    if (category == L"Tunnel") return L"隧道网卡";
    return L"其他网卡";
}

std::wstring localizedActionName(int action, bool zh) {
    if (zh) {
        switch (action) {
        case 1: return L"重启";
        case 2: return L"睡眠";
        default: return L"关机";
        }
    }

    switch (action) {
    case 1: return L"reboot";
    case 2: return L"sleep";
    default: return L"shutdown";
    }
}

std::wstring formatSeconds(int totalSeconds) {
    int hours = totalSeconds / 3600;
    int minutes = (totalSeconds % 3600) / 60;
    int seconds = totalSeconds % 60;

    std::wstringstream ss;
    ss << std::setfill(L'0')
       << std::setw(2) << hours << L":"
       << std::setw(2) << minutes << L":"
       << std::setw(2) << seconds;
    return ss.str();
}

int getEditInt(HWND hwnd, int fallback = 0) {
    wchar_t buffer[32]{};
    GetWindowTextW(hwnd, buffer, static_cast<int>(std::size(buffer)));
    int value = _wtoi(buffer);
    return value >= 0 ? value : fallback;
}

double getEditDouble(HWND hwnd, double fallback = 0.0) {
    wchar_t buffer[64]{};
    GetWindowTextW(hwnd, buffer, static_cast<int>(std::size(buffer)));
    wchar_t* end{};
    double value = wcstod(buffer, &end);
    return end != buffer ? value : fallback;
}
}

bool MainWindow::isChinese() const {
    return m_settings.data.language == 1;
}

MainWindow::MainWindow(HINSTANCE hInstance) : m_hInstance(hInstance) {
    m_scheduler.setOnShutdown([this]() {
        PostMessageW(m_hwnd, WM_APP_EXECUTE_ACTION, 0, 0);
    });
    m_netMonitor.setOnLowTrafficTriggered([this]() {
        PostMessageW(m_hwnd, WM_APP_EXECUTE_ACTION, 1, 0);
    });
}

MainWindow::~MainWindow() {
    removeTrayIcon();
    KillTimer(m_hwnd, TIMER_UI_REFRESH);
    m_netMonitor.stop();
    m_scheduler.cancel();
}

bool MainWindow::create() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWindow::WndProc;
    wc.hInstance = m_hInstance;
    wc.lpszClassName = kWindowClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    m_hwnd = CreateWindowExW(
        0,
        kWindowClass,
        L"AutoShutdown",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        760,
        520,
        nullptr,
        nullptr,
        m_hInstance,
        this);

    return m_hwnd != nullptr;
}

int MainWindow::run() {
    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;

    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<MainWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->handleMessage(msg, wp, lp);
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MainWindow::handleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        createControls();
        applyTheme();
        refreshAdapterList();
        addTrayIcon();

        SetTimer(m_hwnd, TIMER_UI_REFRESH, TIMER_INTERVAL_MS, nullptr);

        m_netMonitor.setOnTrafficUpdate([](double) {});
        if (!m_adapters.empty()) {
            if (m_settings.data.netAdapterIndex == 0) {
                m_settings.data.netAdapterIndex = m_adapters.front().index;
            }
            m_netMonitor.setAdapterIndex(m_settings.data.netAdapterIndex);
            m_netMonitor.setThreshold(m_settings.data.netThresholdKBps * 1024.0,
                                      m_settings.data.netDurationMinutes * kSecondsPerMinute);
            m_netMonitor.setEnabled(m_settings.data.netMonEnabled);
            m_netMonitor.start();
        }
        return 0;

    case WM_SIZE:
        layoutControls(LOWORD(lp), HIWORD(lp));
        if (wp == SIZE_MINIMIZED && Button_GetCheck(m_chkMinimizeToTray) == BST_CHECKED) {
            ShowWindow(m_hwnd, SW_HIDE);
            showBalloon(
                isChinese() ? L"自动关机" : L"AutoShutdown",
                isChinese() ? L"程序仍在通知区域中运行。" : L"The app is still running in the notification area.");
        }
        return 0;

    case WM_TIMER:
        if (wp == TIMER_UI_REFRESH) {
            updateSchedulerStatus(m_scheduler.remainingSeconds());
            updateNetStatus(m_netMonitor.currentRate(), m_netMonitor.secondsBelowThreshold());
        }
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_BTN_START:
            onStartScheduler();
            return 0;
        case IDC_BTN_CANCEL:
            onCancelScheduler();
            return 0;
        case IDC_CHK_NET_ENABLE:
            onToggleNetMonitor(Button_GetCheck(m_chkNetEnable) == BST_CHECKED);
            return 0;
        case IDC_BTN_SAVE:
            onSaveSettings();
            return 0;
        case IDC_CMB_LANGUAGE:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                m_settings.data.language = ComboBox_GetCurSel(m_cmbLanguage) == 1 ? 1 : 0;
                applyTheme();
                refreshAdapterList();
                updateSchedulerStatus(m_scheduler.remainingSeconds());
                updateNetStatus(m_netMonitor.currentRate(), m_netMonitor.secondsBelowThreshold());
            }
            return 0;
        case IDC_LBL_STATUS:
            if (HIWORD(wp) == STN_DBLCLK) {
                MessageBoxW(
                    m_hwnd,
                    isChinese() ? L"作者：零壹元" : L"Author: 零壹元",
                    isChinese() ? L"隐藏信息" : L"Hidden Info",
                    MB_OK | MB_ICONINFORMATION);
            }
            return 0;
        case IDC_RADIO_SHUTDOWN:
        case IDC_RADIO_REBOOT:
        case IDC_RADIO_SLEEP:
            onActionChanged();
            return 0;
        case IDM_TRAY_RESTORE:
            ShowWindow(m_hwnd, SW_RESTORE);
            ShowWindow(m_hwnd, SW_SHOW);
            SetForegroundWindow(m_hwnd);
            return 0;
        case IDM_TRAY_EXIT:
            DestroyWindow(m_hwnd);
            return 0;
        default:
            return 0;
        }

    case WM_CLOSE:
        if (Button_GetCheck(m_chkMinimizeToTray) == BST_CHECKED) {
            ShowWindow(m_hwnd, SW_HIDE);
            return 0;
        }
        DestroyWindow(m_hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_APP_EXECUTE_ACTION:
        onShutdownTriggered();
        return 0;

    case WM_TRAYICON:
        if (lp == WM_LBUTTONDBLCLK) {
            ShowWindow(m_hwnd, SW_RESTORE);
            ShowWindow(m_hwnd, SW_SHOW);
            SetForegroundWindow(m_hwnd);
            return 0;
        }
        if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
            POINT pt{};
            GetCursorPos(&pt);
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, IDM_TRAY_RESTORE, isChinese() ? L"恢复窗口" : L"Restore");
            AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, isChinese() ? L"退出" : L"Exit");
            SetForegroundWindow(m_hwnd);
            TrackPopupMenu(menu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, m_hwnd, nullptr);
            DestroyMenu(menu);
            return 0;
        }
        break;
    }

    return DefWindowProcW(m_hwnd, msg, wp, lp);
}

void MainWindow::createControls() {
    HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));

    m_grpScheduler = CreateWindowExW(0, L"BUTTON", L"Scheduled Shutdown",
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        12, 12, 350, 180, m_hwnd, nullptr, m_hInstance, nullptr);
    m_lblHours = CreateWindowExW(0, L"STATIC", L"Hours",
        WS_CHILD | WS_VISIBLE,
        24, 42, 60, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editHours = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        24, 66, 70, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_EDIT_HOURS), m_hInstance, nullptr);
    m_lblMinutes = CreateWindowExW(0, L"STATIC", L"Minutes",
        WS_CHILD | WS_VISIBLE,
        110, 42, 60, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editMinutes = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"30",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        110, 66, 70, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_EDIT_MINUTES), m_hInstance, nullptr);
    m_lblSeconds = CreateWindowExW(0, L"STATIC", L"Seconds",
        WS_CHILD | WS_VISIBLE,
        196, 42, 60, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editSeconds = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        196, 66, 70, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_EDIT_SECONDS), m_hInstance, nullptr);
    m_btnStart = CreateWindowExW(0, L"BUTTON", L"Start Countdown",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        24, 108, 120, 30, m_hwnd, reinterpret_cast<HMENU>(IDC_BTN_START), m_hInstance, nullptr);
    m_btnCancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        156, 108, 90, 30, m_hwnd, reinterpret_cast<HMENU>(IDC_BTN_CANCEL), m_hInstance, nullptr);
    m_lblCountdown = CreateWindowExW(0, L"STATIC", L"Countdown: idle",
        WS_CHILD | WS_VISIBLE,
        24, 148, 280, 24, m_hwnd, nullptr, m_hInstance, nullptr);

    m_grpNet = CreateWindowExW(0, L"BUTTON", L"Network Monitor",
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        376, 12, 360, 220, m_hwnd, nullptr, m_hInstance, nullptr);
    m_lblAdapter = CreateWindowExW(0, L"STATIC", L"Adapter",
        WS_CHILD | WS_VISIBLE,
        388, 42, 60, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_cmbAdapter = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        388, 66, 330, 200, m_hwnd, reinterpret_cast<HMENU>(IDC_CMB_ADAPTER), m_hInstance, nullptr);
    m_lblThreshold = CreateWindowExW(0, L"STATIC", L"Threshold",
        WS_CHILD | WS_VISIBLE,
        388, 102, 70, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editThreshold = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"10",
        WS_CHILD | WS_VISIBLE,
        388, 126, 90, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_EDIT_THRESHOLD), m_hInstance, nullptr);
    m_lblKBps = CreateWindowExW(0, L"STATIC", L"KB/s",
        WS_CHILD | WS_VISIBLE,
        488, 129, 50, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_lblDuration = CreateWindowExW(0, L"STATIC", L"Low receive duration",
        WS_CHILD | WS_VISIBLE,
        552, 102, 120, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editDuration = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"1",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        552, 126, 70, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_EDIT_DURATION), m_hInstance, nullptr);
    m_lblSec = CreateWindowExW(0, L"STATIC", L"min",
        WS_CHILD | WS_VISIBLE,
        632, 129, 30, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_chkNetEnable = CreateWindowExW(0, L"BUTTON", L"Enable automatic action when receive traffic stays low",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        388, 162, 300, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_CHK_NET_ENABLE), m_hInstance, nullptr);
    m_progressNet = CreateWindowExW(0, PROGRESS_CLASSW, L"",
        WS_CHILD | WS_VISIBLE,
        388, 192, 330, 18, m_hwnd, nullptr, m_hInstance, nullptr);
    m_lblNetStatus = CreateWindowExW(0, L"STATIC", L"Network: waiting for samples",
        WS_CHILD | WS_VISIBLE,
        388, 214, 330, 20, m_hwnd, nullptr, m_hInstance, nullptr);

    m_grpAction = CreateWindowExW(0, L"BUTTON", L"Action",
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        12, 204, 350, 110, m_hwnd, nullptr, m_hInstance, nullptr);
    m_radioShutdown = CreateWindowExW(0, L"BUTTON", L"Shutdown",
        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
        24, 232, 100, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_RADIO_SHUTDOWN), m_hInstance, nullptr);
    m_radioReboot = CreateWindowExW(0, L"BUTTON", L"Reboot",
        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
        132, 232, 100, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_RADIO_REBOOT), m_hInstance, nullptr);
    m_radioSleep = CreateWindowExW(0, L"BUTTON", L"Sleep",
        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
        240, 232, 100, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_RADIO_SLEEP), m_hInstance, nullptr);

    m_lblLanguage = CreateWindowExW(0, L"STATIC", L"Language",
        WS_CHILD | WS_VISIBLE,
        220, 332, 80, 24, m_hwnd, nullptr, m_hInstance, nullptr);
    m_cmbLanguage = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        300, 330, 130, 160, m_hwnd, reinterpret_cast<HMENU>(IDC_CMB_LANGUAGE), m_hInstance, nullptr);
    m_chkMinimizeToTray = CreateWindowExW(0, L"BUTTON", L"Minimize/close to tray",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        24, 332, 180, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_CHK_TRAY), m_hInstance, nullptr);
    m_btnSave = CreateWindowExW(0, L"BUTTON", L"Save Settings",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        24, 368, 120, 30, m_hwnd, reinterpret_cast<HMENU>(IDC_BTN_SAVE), m_hInstance, nullptr);
    m_lblStatus = CreateWindowExW(0, L"STATIC", L"Ready",
        WS_CHILD | WS_VISIBLE | SS_NOTIFY,
        24, 410, 690, 24, m_hwnd, reinterpret_cast<HMENU>(IDC_LBL_STATUS), m_hInstance, nullptr);

    SendMessageW(m_progressNet, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    ComboBox_AddString(m_cmbLanguage, L"English");
    ComboBox_AddString(m_cmbLanguage, L"中文");
    ComboBox_SetCurSel(m_cmbLanguage, isChinese() ? 1 : 0);

    HWND controls[] = {
        m_grpScheduler, m_lblHours, m_editHours, m_lblMinutes, m_editMinutes,
        m_lblSeconds, m_editSeconds, m_btnStart, m_btnCancel, m_lblCountdown,
        m_grpNet, m_lblAdapter, m_cmbAdapter, m_lblThreshold, m_editThreshold,
        m_lblKBps, m_lblDuration, m_editDuration, m_lblSec, m_chkNetEnable,
        m_progressNet, m_lblNetStatus, m_grpAction, m_radioShutdown, m_radioReboot,
        m_radioSleep, m_lblLanguage, m_cmbLanguage, m_chkMinimizeToTray, m_btnSave, m_lblStatus
    };

    for (HWND control : controls) {
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }

    SetWindowTextW(m_editHours, L"0");
    SetWindowTextW(m_editMinutes, std::to_wstring(m_settings.data.schedulerSeconds / 60).c_str());
    SetWindowTextW(m_editSeconds, L"0");
    SetWindowTextW(m_editThreshold, std::to_wstring(static_cast<int>(m_settings.data.netThresholdKBps)).c_str());
    SetWindowTextW(m_editDuration, std::to_wstring(m_settings.data.netDurationMinutes).c_str());

    Button_SetCheck(m_chkNetEnable, m_settings.data.netMonEnabled ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(m_chkMinimizeToTray, m_settings.data.minimizeToTray ? BST_CHECKED : BST_UNCHECKED);

    switch (m_settings.data.action) {
    case 1:
        Button_SetCheck(m_radioReboot, BST_CHECKED);
        break;
    case 2:
        Button_SetCheck(m_radioSleep, BST_CHECKED);
        break;
    default:
        Button_SetCheck(m_radioShutdown, BST_CHECKED);
        break;
    }
}

void MainWindow::layoutControls(int, int) {
}

void MainWindow::applyTheme() {
    const bool zh = isChinese();

    SetWindowTextW(m_hwnd, zh ? L"自动关机" : L"AutoShutdown");
    SetWindowTextW(m_grpScheduler, zh ? L"定时操作" : L"Scheduled Shutdown");
    SetWindowTextW(m_lblHours, zh ? L"小时" : L"Hours");
    SetWindowTextW(m_lblMinutes, zh ? L"分钟" : L"Minutes");
    SetWindowTextW(m_lblSeconds, zh ? L"秒" : L"Seconds");
    SetWindowTextW(m_btnStart, zh ? L"开始倒计时" : L"Start Countdown");
    SetWindowTextW(m_btnCancel, zh ? L"取消" : L"Cancel");

    SetWindowTextW(m_grpNet, zh ? L"网卡监控" : L"Network Monitor");
    SetWindowTextW(m_lblAdapter, zh ? L"网卡" : L"Adapter");
    SetWindowTextW(m_lblThreshold, zh ? L"阈值" : L"Threshold");
    SetWindowTextW(m_lblDuration, zh ? L"低接收持续时间" : L"Low receive duration");
    SetWindowTextW(m_lblSec, zh ? L"分钟" : L"min");
    SetWindowTextW(m_chkNetEnable, zh ? L"接收流量持续低于阈值时自动执行操作" : L"Enable automatic action when receive traffic stays low");

    SetWindowTextW(m_grpAction, zh ? L"执行动作" : L"Action");
    SetWindowTextW(m_radioShutdown, zh ? L"关机" : L"Shutdown");
    SetWindowTextW(m_radioReboot, zh ? L"重启" : L"Reboot");
    SetWindowTextW(m_radioSleep, zh ? L"睡眠" : L"Sleep");

    SetWindowTextW(m_lblLanguage, zh ? L"语言" : L"Language");
    SetWindowTextW(m_chkMinimizeToTray, zh ? L"最小化/关闭到托盘" : L"Minimize/close to tray");
    SetWindowTextW(m_btnSave, zh ? L"保存设置" : L"Save Settings");

    updateSchedulerStatus(m_scheduler.remainingSeconds());
    if (!m_adapters.empty()) {
        updateNetStatus(m_netMonitor.currentRate(), m_netMonitor.secondsBelowThreshold());
    } else {
        SetWindowTextW(m_lblNetStatus, zh ? L"未发现可用网卡。" : L"No active network adapters were found.");
    }
    SetWindowTextW(m_lblStatus, zh ? L"就绪。可配置倒计时或网卡监控触发操作。" : L"Ready. Configure a countdown or network-triggered action.");

    if (m_trayAdded) {
        wcscpy_s(m_nid.szTip, zh ? L"自动关机" : L"AutoShutdown");
        Shell_NotifyIconW(NIM_MODIFY, &m_nid);
    }
}

void MainWindow::refreshAdapterList() {
    const bool zh = isChinese();
    m_adapters = NetworkMonitor::enumerateAdapters();
    ComboBox_ResetContent(m_cmbAdapter);

    int selectedIndex = 0;
    for (size_t index = 0; index < m_adapters.size(); ++index) {
        const auto& adapter = m_adapters[index];
        std::wstring label;
        if (!adapter.category.empty()) {
            label += localizedAdapterCategory(adapter.category, zh);
            label += L" | ";
        }
        label += adapter.name;
        if (!adapter.description.empty()) {
            label += L" - ";
            label += adapter.description;
        }
        int item = ComboBox_AddString(m_cmbAdapter, label.c_str());
        ComboBox_SetItemData(m_cmbAdapter, item, adapter.index);
        if (adapter.index == m_settings.data.netAdapterIndex) {
            selectedIndex = static_cast<int>(index);
        }
    }

    if (!m_adapters.empty()) {
        ComboBox_SetCurSel(m_cmbAdapter, selectedIndex);
    } else {
        SetWindowTextW(m_lblNetStatus, zh ? L"未发现可用网卡。" : L"No active network adapters were found.");
    }
}

void MainWindow::updateSchedulerStatus(int remainingSec) {
    const bool zh = isChinese();
    if (remainingSec > 0) {
        std::wstring text = zh ? L"倒计时：" : L"Countdown: ";
        text += formatSeconds(remainingSec);
        SetWindowTextW(m_lblCountdown, text.c_str());
    } else {
        SetWindowTextW(m_lblCountdown, zh ? L"倒计时：未启动" : L"Countdown: idle");
    }
}

void MainWindow::updateNetStatus(double rate, int belowSec) {
    const bool zh = isChinese();
    std::wstringstream ss;
    ss << (zh ? L"接收速度：" : L"Receive: ") << std::fixed << std::setprecision(2) << (rate / 1024.0)
       << L" KB/s";
    if (Button_GetCheck(m_chkNetEnable) == BST_CHECKED) {
        int durationMinutes = getEditInt(m_editDuration, 1);
        if (durationMinutes < 1) {
            durationMinutes = 1;
        }
        int durationSeconds = durationMinutes * kSecondsPerMinute;
        double belowMinutes = static_cast<double>(belowSec) / kSecondsPerMinute;
        ss << (zh ? L"，持续低于阈值 " : L", below threshold for ")
           << std::fixed << std::setprecision(1)
           << belowMinutes << L" / " << durationMinutes << (zh ? L" 分钟" : L" min");
        int percent = durationSeconds > 0 ? (belowSec * 100) / durationSeconds : 0;
        if (percent > 100) {
            percent = 100;
        }
        SendMessageW(m_progressNet, PBM_SETPOS, percent, 0);
    } else {
        SendMessageW(m_progressNet, PBM_SETPOS, 0, 0);
    }
    SetWindowTextW(m_lblNetStatus, ss.str().c_str());
}

void MainWindow::onShutdownTriggered() {
    onSaveSettings();

    const bool zh = isChinese();
    bool ok = false;
    switch (m_settings.data.action) {
    case 1:
        ok = ShutdownScheduler::doReboot();
        break;
    case 2:
        ok = ShutdownScheduler::doSleep();
        break;
    default:
        ok = ShutdownScheduler::doShutdown();
        break;
    }

    if (!ok) {
        std::wstring msg = zh ? L"执行" : L"Failed to perform ";
        msg += localizedActionName(m_settings.data.action, zh);
        msg += zh ? L"失败，请尝试以足够权限运行程序。" : L". Try running the app with sufficient privileges.";
        MessageBoxW(m_hwnd, msg.c_str(), zh ? L"自动关机" : L"AutoShutdown", MB_ICONERROR | MB_OK);
    }
}

void MainWindow::onStartScheduler() {
    const bool zh = isChinese();
    int hours = getEditInt(m_editHours);
    int minutes = getEditInt(m_editMinutes);
    int seconds = getEditInt(m_editSeconds);
    int totalSeconds = hours * 3600 + minutes * 60 + seconds;

    if (totalSeconds <= 0) {
        MessageBoxW(m_hwnd,
            zh ? L"请输入大于 0 的倒计时时间。" : L"Enter a shutdown time greater than zero.",
            zh ? L"自动关机" : L"AutoShutdown",
            MB_OK | MB_ICONWARNING);
        return;
    }

    m_scheduler.schedule(totalSeconds);
    updateSchedulerStatus(totalSeconds);
    SetWindowTextW(m_lblStatus, zh ? L"倒计时已开始。" : L"Countdown started.");
}

void MainWindow::onCancelScheduler() {
    m_scheduler.cancel();
    updateSchedulerStatus(0);
    SetWindowTextW(m_lblStatus, isChinese() ? L"倒计时已取消。" : L"Countdown cancelled.");
}

void MainWindow::onApplyNetMonitor() {
    int selected = ComboBox_GetCurSel(m_cmbAdapter);
    if (selected == CB_ERR || selected < 0 || selected >= static_cast<int>(m_adapters.size())) {
        return;
    }

    double thresholdKBps = getEditDouble(m_editThreshold, 10.0);
    int durationMinutes = getEditInt(m_editDuration, 1);
    if (durationMinutes < 1) {
        durationMinutes = 1;
    }
    DWORD adapterIndex = static_cast<DWORD>(ComboBox_GetItemData(m_cmbAdapter, selected));

    m_netMonitor.setAdapterIndex(adapterIndex);
    m_netMonitor.setThreshold(thresholdKBps * 1024.0, durationMinutes * kSecondsPerMinute);
}

void MainWindow::onToggleNetMonitor(bool enable) {
    onApplyNetMonitor();
    m_netMonitor.setEnabled(enable);
    if (isChinese()) {
        SetWindowTextW(m_lblStatus, enable ? L"已启用网卡监控触发。" : L"已关闭网卡监控触发。");
    } else {
        SetWindowTextW(m_lblStatus, enable ? L"Network-triggered action enabled." : L"Network-triggered action disabled.");
    }
}

void MainWindow::onActionChanged() {
    if (Button_GetCheck(m_radioReboot) == BST_CHECKED) {
        SetWindowTextW(m_lblStatus, isChinese() ? L"动作已设置为重启。" : L"Action set to reboot.");
    } else if (Button_GetCheck(m_radioSleep) == BST_CHECKED) {
        SetWindowTextW(m_lblStatus, isChinese() ? L"动作已设置为睡眠。" : L"Action set to sleep.");
    } else {
        SetWindowTextW(m_lblStatus, isChinese() ? L"动作已设置为关机。" : L"Action set to shutdown.");
    }
}

void MainWindow::onSaveSettings() {
    onApplyNetMonitor();

    int hours = getEditInt(m_editHours);
    int minutes = getEditInt(m_editMinutes);
    int seconds = getEditInt(m_editSeconds);

    m_settings.data.schedulerSeconds = hours * 3600 + minutes * 60 + seconds;
    m_settings.data.netMonEnabled = Button_GetCheck(m_chkNetEnable) == BST_CHECKED;
    m_settings.data.netThresholdKBps = getEditDouble(m_editThreshold, 10.0);
    m_settings.data.netDurationMinutes = getEditInt(m_editDuration, 1);
    if (m_settings.data.netDurationMinutes < 1) {
        m_settings.data.netDurationMinutes = 1;
    }
    m_settings.data.language = ComboBox_GetCurSel(m_cmbLanguage) == 1 ? 1 : 0;
    m_settings.data.minimizeToTray = Button_GetCheck(m_chkMinimizeToTray) == BST_CHECKED;

    int selected = ComboBox_GetCurSel(m_cmbAdapter);
    if (selected != CB_ERR) {
        m_settings.data.netAdapterIndex = static_cast<DWORD>(ComboBox_GetItemData(m_cmbAdapter, selected));
    }

    if (Button_GetCheck(m_radioReboot) == BST_CHECKED) {
        m_settings.data.action = 1;
    } else if (Button_GetCheck(m_radioSleep) == BST_CHECKED) {
        m_settings.data.action = 2;
    } else {
        m_settings.data.action = 0;
    }

    m_settings.save();
    SetWindowTextW(m_lblStatus, isChinese() ? L"设置已保存。" : L"Settings saved.");
}

void MainWindow::addTrayIcon() {
    if (m_trayAdded) {
        return;
    }

    m_nid = {};
    m_nid.cbSize = sizeof(m_nid);
    m_nid.hWnd = m_hwnd;
    m_nid.uID = 1;
    m_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    m_nid.uCallbackMessage = WM_TRAYICON;
    m_nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(m_nid.szTip, isChinese() ? L"自动关机" : L"AutoShutdown");

    m_trayAdded = Shell_NotifyIconW(NIM_ADD, &m_nid) == TRUE;
}

void MainWindow::removeTrayIcon() {
    if (m_trayAdded) {
        Shell_NotifyIconW(NIM_DELETE, &m_nid);
        m_trayAdded = false;
    }
}

void MainWindow::showBalloon(const wchar_t* title, const wchar_t* msg) {
    if (!m_trayAdded) {
        return;
    }

    NOTIFYICONDATAW balloon = m_nid;
    balloon.uFlags = NIF_INFO;
    wcscpy_s(balloon.szInfoTitle, title);
    wcscpy_s(balloon.szInfo, msg);
    balloon.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &balloon);
}
