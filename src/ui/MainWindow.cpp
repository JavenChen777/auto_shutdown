#include "MainWindow.h"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace {
constexpr wchar_t kWindowClass[] = L"AutoShutdownMainWindow";

constexpr COLORREF kColorWindow          = RGB(240, 240, 240);  // outer shell
constexpr COLORREF kColorSurface         = RGB(249, 249, 249);  // panel background
constexpr COLORREF kColorInput           = RGB(255, 255, 255);  // edit / combo fill
constexpr COLORREF kColorCard            = RGB(255, 255, 255);  // card background
constexpr COLORREF kColorShadow          = RGB(210, 210, 210);
constexpr COLORREF kColorBorder          = RGB(200, 200, 200);  // general borders
constexpr COLORREF kColorWorkspaceBorder = RGB(180, 180, 180);  // outer frame
constexpr COLORREF kColorText            = RGB(23,  23,  23);   // primary text
constexpr COLORREF kColorMuted           = RGB(110, 110, 110);  // secondary text
constexpr COLORREF kColorAccent          = RGB(0,   99,  177);  // blue accent
constexpr COLORREF kColorAccentSoft      = RGB(204, 228, 247);  // soft accent
constexpr COLORREF kColorSuccess         = RGB(0,   137, 65);   // green
constexpr COLORREF kColorButtonSecondary = RGB(238, 238, 238);  // secondary button
constexpr COLORREF kColorListSelected    = RGB(204, 228, 247);  // list selection bg
constexpr COLORREF kColorListHoverBorder = RGB(0,   99,  177);  // selection border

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
constexpr int IDC_CMB_PROCESS       = 116;
constexpr int IDC_CHK_LOCK_PROCESS  = 117;

constexpr UINT WM_APP_EXECUTE_ACTION = WM_APP + 2;
constexpr UINT WM_APP_REFRESH_COMBO   = WM_APP + 3;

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

std::wstring formatRateText(double bytesPerSec) {
    std::wstringstream ss;
    ss << std::fixed << std::setprecision(2);
    const double kbps = bytesPerSec / 1024.0;
    if (kbps >= 1024.0) {
        ss << (kbps / 1024.0) << L" MB/s";
    } else {
        ss << kbps << L" KB/s";
    }
    return ss.str();
}

int getEditInt(HWND hwnd, int fallback = 0) {
    wchar_t buffer[32]{};
    GetWindowTextW(hwnd, buffer, static_cast<int>(std::size(buffer)));
    int value = _wtoi(buffer);
    return value >= 0 ? value : fallback;
}

int clampInt(int value, int minValue, int maxValue) {
    return (std::max)(minValue, (std::min)(value, maxValue));
}

int normalizeCountdownInputs(HWND editHours, HWND editMinutes, HWND editSeconds) {
    int hours = (std::max)(0, getEditInt(editHours));
    int minutes = (std::max)(0, getEditInt(editMinutes));
    int seconds = (std::max)(0, getEditInt(editSeconds));

    minutes += seconds / 60;
    seconds %= 60;
    hours += minutes / 60;
    minutes %= 60;

    hours = clampInt(hours, 0, 99999);

    SetWindowTextW(editHours, std::to_wstring(hours).c_str());
    SetWindowTextW(editMinutes, std::to_wstring(minutes).c_str());
    SetWindowTextW(editSeconds, std::to_wstring(seconds).c_str());

    return hours * 3600 + minutes * 60 + seconds;
}

double getEditDouble(HWND hwnd, double fallback = 0.0) {
    wchar_t buffer[64]{};
    GetWindowTextW(hwnd, buffer, static_cast<int>(std::size(buffer)));
    wchar_t* end{};
    double value = wcstod(buffer, &end);
    return end != buffer ? value : fallback;
}

HFONT createUiFont(int pointSize, int weight = FW_NORMAL) {
    HDC screen = GetDC(nullptr);
    const int height = -MulDiv(pointSize, GetDeviceCaps(screen, LOGPIXELSY), 72);
    ReleaseDC(nullptr, screen);

    return CreateFontW(
        height,
        0,
        0,
        0,
        weight,
        FALSE,
        FALSE,
        FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY,
        VARIABLE_PITCH,
        L"Segoe UI");
}

void shrinkRect(RECT& rect, int dx, int dy) {
    rect.left += dx;
    rect.top += dy;
    rect.right -= dx;
    rect.bottom -= dy;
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
    if (m_fontUiBold) {
        DeleteObject(m_fontUiBold);
    }
    if (m_fontUi) {
        DeleteObject(m_fontUi);
    }
    if (m_brushSurface) {
        DeleteObject(m_brushSurface);
    }
    if (m_brushInput) {
        DeleteObject(m_brushInput);
    }
    if (m_brushWindow) {
        DeleteObject(m_brushWindow);
    }
}

bool MainWindow::create() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWindow::WndProc;
    wc.hInstance = m_hInstance;
    wc.lpszClassName = kWindowClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(m_hInstance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(m_hInstance, MAKEINTRESOURCEW(IDI_TRAY), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.hbrBackground = nullptr;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    m_hwnd = CreateWindowExW(
        0,
        kWindowClass,
        L"AutoShutdown",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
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
        {
            RECT rect{};
            GetClientRect(m_hwnd, &rect);
            layoutControls(rect.right - rect.left, rect.bottom - rect.top);
        }
        refreshAdapterList();
        addTrayIcon();

        // Defer a combo repaint until after ShowWindow so the initial selection is
        // painted correctly (ComboBox_SetCurSel during WM_CREATE fires before the
        // window is visible and the WM_DRAWITEM never reaches the screen).
        PostMessageW(m_hwnd, WM_APP_REFRESH_COMBO, 0, 0);

        SetTimer(m_hwnd, TIMER_UI_REFRESH, TIMER_INTERVAL_MS, nullptr);

        m_netMonitor.setOnTrafficUpdate([](double) {});
        if (!m_adapters.empty()) {
            if (m_settings.data.netAdapterIndex == 0) {
                m_settings.data.netAdapterIndex = m_adapters.front().index;
            }
            m_netMonitor.setAdapterIndex(m_settings.data.netAdapterIndex);
            m_netMonitor.setThreshold(m_settings.data.netThresholdKBps * 1024.0,
                                      m_settings.data.netDurationMinutes * kSecondsPerMinute);
            m_netMonitor.setLockedProcess(m_settings.data.netLockedProcessId,
                                          m_settings.data.netLockProcessEnabled);
            m_netMonitor.setEnabled(m_settings.data.netMonEnabled);
            m_netMonitor.start();
        }
        refreshProcessList();
        return 0;

    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) {
            layoutControls(LOWORD(lp), HIWORD(lp));
            RedrawWindow(m_hwnd, nullptr, nullptr,
                RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        }
        if (wp == SIZE_MINIMIZED && m_settings.data.minimizeToTray) {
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
            refreshProcessList();
        }
        return 0;

    case WM_ERASEBKGND: {
        RECT rect{};
        GetClientRect(m_hwnd, &rect);
        FillRect(reinterpret_cast<HDC>(wp), &rect, m_brushWindow);
        return 1;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(m_hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, m_brushWindow);
        paintSurface(hdc);
        EndPaint(m_hwnd, &ps);
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        HWND control = reinterpret_cast<HWND>(lp);
        COLORREF textColor = kColorText;
        if (control == m_lblStatus) {
            textColor = kColorText;
        } else if (control == m_lblNetStatus) {
            textColor = kColorMuted;
        } else if (control == m_lblCountdown || control == m_grpScheduler || control == m_grpNet || control == m_grpAction) {
            textColor = kColorText;
        }
        SetTextColor(hdc, textColor);
        SetBkMode(hdc, TRANSPARENT);
        return reinterpret_cast<LRESULT>(m_brushSurface);
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, kColorText);
        SetBkColor(hdc, kColorInput);
        return reinterpret_cast<LRESULT>(m_brushInput);
    }

    case WM_DRAWITEM:
        if (wp == IDC_BTN_START || wp == IDC_BTN_CANCEL || wp == IDC_BTN_SAVE) {
            drawButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        } else if (wp == IDC_CMB_ADAPTER || wp == IDC_CMB_LANGUAGE || wp == IDC_CMB_PROCESS) {
            drawListItem(reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        } else {
            drawToggleControl(reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        }
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_EDIT_MINUTES:
            if (HIWORD(wp) == EN_KILLFOCUS) {
                normalizeCountdownInputs(m_editHours, m_editMinutes, m_editSeconds);
            }
            return 0;
        case IDC_EDIT_SECONDS:
            if (HIWORD(wp) == EN_KILLFOCUS) {
                normalizeCountdownInputs(m_editHours, m_editMinutes, m_editSeconds);
            }
            return 0;
        case IDC_BTN_START:
            onStartScheduler();
            return 0;
        case IDC_BTN_CANCEL:
            onCancelScheduler();
            return 0;
        case IDC_CMB_ADAPTER:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                onApplyNetMonitor();
            }
            return 0;
        case IDC_CMB_PROCESS:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                onApplyNetMonitor();
            }
            return 0;
        case IDC_CHK_NET_ENABLE:
            if (HIWORD(wp) == BN_CLICKED) {
                toggleCheckbox(m_chkNetEnable);
                onToggleNetMonitor(m_settings.data.netMonEnabled);
            }
            return 0;
        case IDC_CHK_LOCK_PROCESS:
            if (HIWORD(wp) == BN_CLICKED) {
                toggleCheckbox(m_chkLockProcess);
                onApplyNetMonitor();
            }
            return 0;
        case IDC_BTN_SAVE:
            onSaveSettings();
            return 0;
        case IDC_CMB_LANGUAGE:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                m_settings.data.language = ComboBox_GetCurSel(m_cmbLanguage) == 1 ? 1 : 0;
                applyTheme();
                refreshAdapterList();
                refreshProcessList();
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
            if (HIWORD(wp) == BN_CLICKED) {
                setSelectedActionControl(LOWORD(wp));
            }
            onActionChanged();
            return 0;
        case IDC_CHK_TRAY:
            if (HIWORD(wp) == BN_CLICKED) {
                toggleCheckbox(m_chkMinimizeToTray);
            }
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
        if (m_settings.data.minimizeToTray) {
            ShowWindow(m_hwnd, SW_HIDE);
            return 0;
        }
        DestroyWindow(m_hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_APP_REFRESH_COMBO:
        InvalidateRect(m_cmbAdapter, nullptr, TRUE);
        UpdateWindow(m_cmbAdapter);
        return 0;

    case WM_APP_EXECUTE_ACTION:
        if (wp == 1) { // Network monitor triggered this
            onToggleNetMonitor(false);
            Button_SetCheck(m_chkNetEnable, BST_UNCHECKED);
        }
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
    ensureUiResources();

    m_grpScheduler = CreateWindowExW(0, L"STATIC", L"Scheduled Shutdown",
        WS_CHILD | WS_VISIBLE,
        12, 12, 350, 180, m_hwnd, nullptr, m_hInstance, nullptr);
    m_lblHours = CreateWindowExW(0, L"STATIC", L"Hours",
        WS_CHILD | WS_VISIBLE,
        24, 42, 60, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editHours = CreateWindowExW(0, L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        24, 66, 70, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_HOURS)), m_hInstance, nullptr);
    m_lblMinutes = CreateWindowExW(0, L"STATIC", L"Minutes",
        WS_CHILD | WS_VISIBLE,
        110, 42, 60, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editMinutes = CreateWindowExW(0, L"EDIT", L"30",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        110, 66, 70, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_MINUTES)), m_hInstance, nullptr);
    m_lblSeconds = CreateWindowExW(0, L"STATIC", L"Seconds",
        WS_CHILD | WS_VISIBLE,
        196, 42, 60, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editSeconds = CreateWindowExW(0, L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        196, 66, 70, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_SECONDS)), m_hInstance, nullptr);
    m_btnStart = CreateWindowExW(0, L"BUTTON", L"Start Countdown",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        24, 108, 120, 30, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_START)), m_hInstance, nullptr);
    m_btnCancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        156, 108, 90, 30, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_CANCEL)), m_hInstance, nullptr);
    m_lblCountdown = CreateWindowExW(0, L"STATIC", L"Countdown: idle",
        WS_CHILD | WS_VISIBLE,
        24, 148, 280, 24, m_hwnd, nullptr, m_hInstance, nullptr);

    m_grpNet = CreateWindowExW(0, L"STATIC", L"Network Monitor",
        WS_CHILD | WS_VISIBLE,
        376, 12, 360, 220, m_hwnd, nullptr, m_hInstance, nullptr);
    m_lblAdapter = CreateWindowExW(0, L"STATIC", L"Adapter",
        WS_CHILD | WS_VISIBLE,
        388, 42, 60, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_cmbAdapter = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS,
        388, 66, 330, 220, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CMB_ADAPTER)), m_hInstance, nullptr);
    m_lblThreshold = CreateWindowExW(0, L"STATIC", L"Threshold",
        WS_CHILD | WS_VISIBLE,
        388, 102, 70, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editThreshold = CreateWindowExW(0, L"EDIT", L"10",
        WS_CHILD | WS_VISIBLE,
        388, 126, 90, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_THRESHOLD)), m_hInstance, nullptr);
    m_lblKBps = CreateWindowExW(0, L"STATIC", L"KB/s",
        WS_CHILD | WS_VISIBLE,
        488, 129, 50, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_lblProcess = CreateWindowExW(0, L"STATIC", L"Top processes",
        WS_CHILD | WS_VISIBLE,
        388, 156, 120, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_cmbProcess = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS,
        388, 180, 330, 200, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CMB_PROCESS)), m_hInstance, nullptr);
    m_chkLockProcess = CreateWindowExW(0, L"BUTTON", L"Lock monitoring to selected process",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        388, 212, 300, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_LOCK_PROCESS)), m_hInstance, nullptr);
    m_lblDuration = CreateWindowExW(0, L"STATIC", L"Low receive duration",
        WS_CHILD | WS_VISIBLE,
        552, 248, 120, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_editDuration = CreateWindowExW(0, L"EDIT", L"1",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        552, 272, 70, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_DURATION)), m_hInstance, nullptr);
    m_lblSec = CreateWindowExW(0, L"STATIC", L"min",
        WS_CHILD | WS_VISIBLE,
        632, 275, 30, 20, m_hwnd, nullptr, m_hInstance, nullptr);
    m_chkNetEnable = CreateWindowExW(0, L"BUTTON", L"Enable automatic action when receive traffic stays low",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        388, 304, 300, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_NET_ENABLE)), m_hInstance, nullptr);
    m_progressNet = CreateWindowExW(0, PROGRESS_CLASSW, L"",
        WS_CHILD | WS_VISIBLE,
        388, 334, 330, 18, m_hwnd, nullptr, m_hInstance, nullptr);
    m_lblNetStatus = CreateWindowExW(0, L"STATIC", L"Network: waiting for samples",
        WS_CHILD | WS_VISIBLE,
        388, 356, 330, 20, m_hwnd, nullptr, m_hInstance, nullptr);

    m_grpAction = CreateWindowExW(0, L"STATIC", L"Action",
        WS_CHILD | WS_VISIBLE,
        12, 204, 350, 110, m_hwnd, nullptr, m_hInstance, nullptr);
    m_radioShutdown = CreateWindowExW(0, L"BUTTON", L"Shutdown",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        24, 232, 100, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_RADIO_SHUTDOWN)), m_hInstance, nullptr);
    m_radioReboot = CreateWindowExW(0, L"BUTTON", L"Reboot",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        132, 232, 100, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_RADIO_REBOOT)), m_hInstance, nullptr);
    m_radioSleep = CreateWindowExW(0, L"BUTTON", L"Sleep",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        240, 232, 100, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_RADIO_SLEEP)), m_hInstance, nullptr);

    m_lblLanguage = CreateWindowExW(0, L"STATIC", L"Language",
        WS_CHILD | WS_VISIBLE,
        220, 332, 80, 24, m_hwnd, nullptr, m_hInstance, nullptr);
    m_cmbLanguage = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS,
        300, 330, 130, 120, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CMB_LANGUAGE)), m_hInstance, nullptr);
    m_chkMinimizeToTray = CreateWindowExW(0, L"BUTTON", L"Minimize/close to tray",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        24, 332, 180, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_TRAY)), m_hInstance, nullptr);
    m_btnSave = CreateWindowExW(0, L"BUTTON", L"Save Settings",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        24, 368, 120, 30, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SAVE)), m_hInstance, nullptr);
    m_lblStatus = CreateWindowExW(0, L"STATIC", L"Ready",
        WS_CHILD | WS_VISIBLE | SS_NOTIFY,
        24, 410, 690, 24, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LBL_STATUS)), m_hInstance, nullptr);

    SendMessageW(m_progressNet, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    SendMessageW(m_progressNet, PBM_SETBKCOLOR, 0, static_cast<LPARAM>(kColorInput));
    SendMessageW(m_progressNet, PBM_SETBARCOLOR, 0, static_cast<LPARAM>(kColorAccent));
    ComboBox_SetItemHeight(m_cmbAdapter, -1, 26);
    ComboBox_SetItemHeight(m_cmbAdapter, 0, 24);
    ComboBox_SetItemHeight(m_cmbProcess, -1, 26);
    ComboBox_SetItemHeight(m_cmbProcess, 0, 24);
    ComboBox_SetItemHeight(m_cmbLanguage, -1, 26);
    ComboBox_SetItemHeight(m_cmbLanguage, 0, 24);
    SendMessageW(m_cmbAdapter, CB_SETMINVISIBLE, 8, 0);
    SendMessageW(m_cmbProcess, CB_SETMINVISIBLE, 8, 0);
    SendMessageW(m_cmbLanguage, CB_SETMINVISIBLE, 6, 0);
    ComboBox_AddString(m_cmbLanguage, L"English");
    ComboBox_AddString(m_cmbLanguage, L"中文");
    ComboBox_SetCurSel(m_cmbLanguage, isChinese() ? 1 : 0);

    HWND regularControls[] = {
        m_lblHours, m_editHours, m_lblMinutes, m_editMinutes, m_lblSeconds, m_editSeconds,
        m_btnStart, m_btnCancel, m_lblAdapter, m_cmbAdapter, m_lblThreshold, m_editThreshold,
        m_lblKBps, m_lblProcess, m_cmbProcess, m_chkLockProcess, m_lblDuration, m_editDuration,
        m_lblSec, m_chkNetEnable, m_lblNetStatus,
        m_radioShutdown, m_radioReboot, m_radioSleep, m_lblLanguage, m_cmbLanguage,
        m_chkMinimizeToTray, m_btnSave, m_lblStatus
    };
    for (HWND control : regularControls) {
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_fontUi), TRUE);
    }

    HWND emphasisControls[] = {m_grpScheduler, m_grpNet, m_grpAction, m_lblCountdown};
    for (HWND control : emphasisControls) {
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_fontUiBold), TRUE);
    }

    SetWindowTextW(m_editHours, L"0");
    SendMessageW(m_editHours, EM_LIMITTEXT, 5, 0);
    SendMessageW(m_editMinutes, EM_LIMITTEXT, 2, 0);
    SendMessageW(m_editSeconds, EM_LIMITTEXT, 2, 0);

    const int savedSeconds = (std::max)(0, m_settings.data.schedulerSeconds);
    const int savedHours = savedSeconds / 3600;
    const int savedMinutes = (savedSeconds % 3600) / 60;
    const int savedRemainderSeconds = savedSeconds % 60;
    SetWindowTextW(m_editHours, std::to_wstring(savedHours).c_str());
    SetWindowTextW(m_editMinutes, std::to_wstring(savedMinutes).c_str());
    SetWindowTextW(m_editSeconds, std::to_wstring(savedRemainderSeconds).c_str());
    SetWindowTextW(m_editThreshold, std::to_wstring(static_cast<int>(m_settings.data.netThresholdKBps)).c_str());
    SetWindowTextW(m_editDuration, std::to_wstring(m_settings.data.netDurationMinutes).c_str());

    Button_SetCheck(m_chkNetEnable, m_settings.data.netMonEnabled ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(m_chkLockProcess, m_settings.data.netLockProcessEnabled ? BST_CHECKED : BST_UNCHECKED);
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

void MainWindow::layoutControls(int cx, int cy) {
    if (!m_grpScheduler) {
        return;
    }

    const int margin = 20;
    const int gap = 14;
    const int contentWidth = (std::max)(680, cx - margin * 2);
    const int leftWidth = (std::max)(330, (contentWidth - gap) * 46 / 100);
    const int rightWidth = contentWidth - leftWidth - gap;
    const int schedulerHeight = 176;
    const int actionHeight = 104;
    const int netHeight = 378;
    const int top = 22;
    const int leftX = margin;
    const int rightX = leftX + leftWidth + gap;
    const int actionY = top + schedulerHeight + 14;
    const int footerY = actionY + actionHeight + 18;
    const int workspaceBottom = cy - 14;

    m_rectWorkspace = {margin - 10, 12, cx - margin + 10, workspaceBottom};
    m_rectScheduler = {leftX, top, leftX + leftWidth, top + schedulerHeight};
    m_rectNet = {rightX, top, rightX + rightWidth, top + netHeight};
    m_rectAction = {leftX, actionY, leftX + leftWidth, actionY + actionHeight};
    m_rectStatus = {leftX, cy - 42, cx - margin, cy - 14};

    MoveWindow(m_grpScheduler, leftX, top, leftWidth, schedulerHeight, TRUE);
    MoveWindow(m_lblHours, leftX + 18, top + 18, 72, 20, TRUE);
    MoveWindow(m_editHours, leftX + 18, top + 44, 84, 26, TRUE);
    MoveWindow(m_lblMinutes, leftX + 114, top + 18, 72, 20, TRUE);
    MoveWindow(m_editMinutes, leftX + 114, top + 44, 84, 26, TRUE);
    MoveWindow(m_lblSeconds, leftX + 210, top + 18, 72, 20, TRUE);
    MoveWindow(m_editSeconds, leftX + 210, top + 44, 84, 26, TRUE);
    MoveWindow(m_btnStart, leftX + 18, top + 92, 128, 30, TRUE);
    MoveWindow(m_btnCancel, leftX + 154, top + 92, 104, 30, TRUE);
    MoveWindow(m_lblCountdown, leftX + 18, top + 136, leftWidth - 36, 20, TRUE);

    MoveWindow(m_grpNet, rightX, top, rightWidth, netHeight, TRUE);
    MoveWindow(m_lblAdapter, rightX + 18, top + 18, 96, 20, TRUE);
    MoveWindow(m_cmbAdapter, rightX + 18, top + 44, rightWidth - 36, 220, TRUE);
    MoveWindow(m_lblThreshold, rightX + 18, top + 158, 76, 20, TRUE);
    MoveWindow(m_editThreshold, rightX + 18, top + 184, 92, 26, TRUE);
    MoveWindow(m_lblKBps, rightX + 120, top + 187, 56, 20, TRUE);
    MoveWindow(m_lblProcess, rightX + 18, top + 220, 120, 20, TRUE);
    MoveWindow(m_cmbProcess, rightX + 18, top + 246, rightWidth - 36, 220, TRUE);
    MoveWindow(m_chkLockProcess, rightX + 18, top + 278, rightWidth - 36, 24, TRUE);
    MoveWindow(m_lblDuration, rightX + rightWidth - 180, top + 304, 144, 20, TRUE);
    MoveWindow(m_editDuration, rightX + rightWidth - 180, top + 330, 72, 26, TRUE);
    MoveWindow(m_lblSec, rightX + rightWidth - 98, top + 333, 40, 20, TRUE);
    MoveWindow(m_chkNetEnable, rightX + 18, top + 330, rightWidth - 196, 24, TRUE);
    MoveWindow(m_progressNet, rightX + 18, top + 356, rightWidth - 36, 14, TRUE);
    MoveWindow(m_lblNetStatus, rightX + 18, top + 376, rightWidth - 36, 18, TRUE);

    MoveWindow(m_grpAction, leftX, actionY, leftWidth, actionHeight, TRUE);
    MoveWindow(m_radioShutdown, leftX + 18, actionY + 40, 96, 24, TRUE);
    MoveWindow(m_radioReboot, leftX + 122, actionY + 40, 96, 24, TRUE);
    MoveWindow(m_radioSleep, leftX + 226, actionY + 40, 96, 24, TRUE);

    MoveWindow(m_chkMinimizeToTray, leftX, footerY, leftWidth, 24, TRUE);
    MoveWindow(m_lblLanguage, leftX + 18, footerY + 32, 72, 20, TRUE);
    MoveWindow(m_cmbLanguage, leftX + 96, footerY + 30, leftWidth - 114, 120, TRUE);
    MoveWindow(m_btnSave, leftX, footerY + 66, 136, 30, TRUE);
    MoveWindow(m_lblStatus, m_rectStatus.left + 12, m_rectStatus.top + 5, (m_rectStatus.right - m_rectStatus.left) - 24, 18, TRUE);

    RedrawWindow(m_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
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
    SetWindowTextW(m_lblProcess, zh ? L"高占用进程" : L"Top active processes");
    SetWindowTextW(m_chkLockProcess, zh ? L"锁定为选中进程监控" : L"Lock monitoring to selected process");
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

    InvalidateRect(m_hwnd, nullptr, TRUE);
}

void MainWindow::ensureUiResources() {
    if (!m_fontUi) {
        m_fontUi = createUiFont(11);
    }
    if (!m_fontUiBold) {
        m_fontUiBold = createUiFont(11, FW_BOLD);
    }
    if (!m_brushWindow) {
        m_brushWindow = CreateSolidBrush(kColorWindow);
    }
    if (!m_brushSurface) {
        m_brushSurface = CreateSolidBrush(kColorSurface);
    }
    if (!m_brushInput) {
        m_brushInput = CreateSolidBrush(kColorInput);
    }
}

void MainWindow::paintSurface(HDC hdc) {
    if (m_rectWorkspace.right > m_rectWorkspace.left && m_rectWorkspace.bottom > m_rectWorkspace.top) {
        HBRUSH workspaceBrush = CreateSolidBrush(kColorWindow);
        HPEN framePen = CreatePen(PS_SOLID, 1, kColorWorkspaceBorder);
        HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, workspaceBrush));
        HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, framePen));
        Rectangle(hdc, m_rectWorkspace.left, m_rectWorkspace.top, m_rectWorkspace.right, m_rectWorkspace.bottom);
        SelectObject(hdc, oldPen);
        SelectObject(hdc, oldBrush);
        DeleteObject(workspaceBrush);
        DeleteObject(framePen);
    }

    drawCard(hdc, m_rectScheduler, RGB(56, 110, 163));
    drawCard(hdc, m_rectNet, kColorAccent);
    drawCard(hdc, m_rectAction, kColorSuccess);
    if (m_rectStatus.right > m_rectStatus.left && m_rectStatus.bottom > m_rectStatus.top) {
        HBRUSH panelBrush = CreateSolidBrush(kColorCard);
        HPEN panelPen = CreatePen(PS_SOLID, 1, kColorBorder);
        HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, panelPen));
        HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, panelBrush));
        Rectangle(hdc, m_rectStatus.left, m_rectStatus.top, m_rectStatus.right, m_rectStatus.bottom);
        SelectObject(hdc, oldBrush);
        SelectObject(hdc, oldPen);
        DeleteObject(panelPen);
        DeleteObject(panelBrush);
    }

    // Draw visible borders around input edit fields and combo boxes
    if (m_editHours) {
        HWND inputControls[] = { m_editHours, m_editMinutes, m_editSeconds, m_editThreshold, m_editDuration };
        HPEN inputPen = CreatePen(PS_SOLID, 1, kColorBorder);
        HPEN oldInputPen = static_cast<HPEN>(SelectObject(hdc, inputPen));
        HBRUSH oldInputBrush = static_cast<HBRUSH>(SelectObject(hdc, GetStockObject(NULL_BRUSH)));
        for (HWND ctrl : inputControls) {
            if (!ctrl) continue;
            RECT r;
            GetWindowRect(ctrl, &r);
            MapWindowPoints(HWND_DESKTOP, m_hwnd, reinterpret_cast<POINT*>(&r), 2);
            Rectangle(hdc, r.left - 1, r.top - 1, r.right + 1, r.bottom + 1);
        }
        SelectObject(hdc, oldInputPen);
        SelectObject(hdc, oldInputBrush);
        DeleteObject(inputPen);
    }
}

void MainWindow::drawCard(HDC hdc, const RECT& rect, COLORREF accentColor) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    HBRUSH cardBrush = CreateSolidBrush(kColorCard);
    HBRUSH accentBrush = CreateSolidBrush(accentColor == kColorAccent ? kColorAccent : accentColor);
    HPEN borderPen = CreatePen(PS_SOLID, 1, kColorBorder);

    SelectObject(hdc, borderPen);
    SelectObject(hdc, cardBrush);
    Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);

    RECT accentRect = rect;
    accentRect.bottom = accentRect.top + 2;
    shrinkRect(accentRect, 1, 0);
    SelectObject(hdc, GetStockObject(NULL_PEN));
    SelectObject(hdc, accentBrush);
    Rectangle(hdc, accentRect.left, accentRect.top, accentRect.right, accentRect.bottom);

    DeleteObject(borderPen);
    DeleteObject(accentBrush);
    DeleteObject(cardBrush);
}

void MainWindow::drawButton(const DRAWITEMSTRUCT* drawItem) {
    if (!drawItem || drawItem->CtlType != ODT_BUTTON) {
        return;
    }

    const bool isPrimary = drawItem->CtlID == IDC_BTN_START || drawItem->CtlID == IDC_BTN_SAVE;
    const bool isPressed = (drawItem->itemState & ODS_SELECTED) != 0;
    const bool isHot = (drawItem->itemState & ODS_HOTLIGHT) != 0;
    const bool isDisabled = (drawItem->itemState & ODS_DISABLED) != 0;

    COLORREF fill = isPrimary ? kColorAccent : kColorButtonSecondary;
    COLORREF border = isPrimary ? kColorAccent : kColorBorder;
    COLORREF text = isPrimary ? RGB(255, 255, 255) : kColorText;

    if (drawItem->CtlID == IDC_BTN_SAVE) {
        fill = kColorSuccess;
        border = kColorSuccess;
    }

    if (isPressed) {
        fill = RGB(
            (std::max)(0, static_cast<int>(GetRValue(fill)) - 18),
            (std::max)(0, static_cast<int>(GetGValue(fill)) - 18),
            (std::max)(0, static_cast<int>(GetBValue(fill)) - 18));
    } else if (isHot && !isDisabled) {
        fill = isPrimary ? RGB(0, 84, 153) : RGB(225, 225, 225);
    }

    if (isDisabled) {
        fill = RGB(214, 220, 226);
        border = fill;
        text = RGB(120, 130, 140);
    }

    HDC hdc = drawItem->hDC;
    RECT rect = drawItem->rcItem;

    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
    HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, brush));

    Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text);
    SelectObject(hdc, m_fontUiBold);

    wchar_t caption[128]{};
    GetWindowTextW(drawItem->hwndItem, caption, static_cast<int>(std::size(caption)));
    DrawTextW(hdc, caption, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if ((drawItem->itemState & ODS_FOCUS) != 0) {
        RECT focusRect = rect;
        shrinkRect(focusRect, 3, 3);
        DrawFocusRect(hdc, &focusRect);
    }

    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
    DeleteObject(brush);
}

void MainWindow::drawToggleControl(const DRAWITEMSTRUCT* drawItem) {
    if (!drawItem || drawItem->CtlType != ODT_BUTTON) {
        return;
    }

    const bool isRadio = drawItem->CtlID == IDC_RADIO_SHUTDOWN ||
                         drawItem->CtlID == IDC_RADIO_REBOOT ||
                         drawItem->CtlID == IDC_RADIO_SLEEP;
    const UINT selectedActionId = m_settings.data.action == 1
        ? IDC_RADIO_REBOOT
        : (m_settings.data.action == 2 ? IDC_RADIO_SLEEP : IDC_RADIO_SHUTDOWN);
    const bool isChecked = isRadio
        ? drawItem->CtlID == selectedActionId
        : (drawItem->hwndItem == m_chkNetEnable
            ? m_settings.data.netMonEnabled
            : (drawItem->hwndItem == m_chkLockProcess
                ? m_settings.data.netLockProcessEnabled
            : (drawItem->hwndItem == m_chkMinimizeToTray
                ? m_settings.data.minimizeToTray
                : Button_GetCheck(drawItem->hwndItem) == BST_CHECKED)));
    const bool isPressed = (drawItem->itemState & ODS_SELECTED) != 0;
    const bool isDisabled = (drawItem->itemState & ODS_DISABLED) != 0;
    const bool isFocused = (drawItem->itemState & ODS_FOCUS) != 0;

    HDC hdc = drawItem->hDC;
    RECT rect = drawItem->rcItem;

    FillRect(hdc, &rect, m_brushSurface);

    if (isRadio && isChecked) {
        RECT selectedRect = rect;
        selectedRect.right -= 2;
        HBRUSH selectedBrush = CreateSolidBrush(kColorAccentSoft);
        HPEN selectedPen = CreatePen(PS_SOLID, 1, kColorAccent);
        HPEN oldSelectedPen = static_cast<HPEN>(SelectObject(hdc, selectedPen));
        HBRUSH oldSelectedBrush = static_cast<HBRUSH>(SelectObject(hdc, selectedBrush));
        RoundRect(hdc, selectedRect.left, selectedRect.top, selectedRect.right, selectedRect.bottom, 10, 10);
        SelectObject(hdc, oldSelectedBrush);
        SelectObject(hdc, oldSelectedPen);
        DeleteObject(selectedPen);
        DeleteObject(selectedBrush);
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, isDisabled ? RGB(120, 130, 140) : kColorText);
    SelectObject(hdc, m_fontUi);

    RECT indicator = rect;
    indicator.right = indicator.left + 20;
    indicator.top += 2;
    indicator.bottom = indicator.top + 20;

    COLORREF outline = isChecked ? RGB(0, 84, 153) : kColorBorder;
    COLORREF fill = kColorInput;
    COLORREF mark = isChecked ? RGB(0, 84, 153) : kColorInput;
    if (isPressed && !isDisabled) {
        fill = RGB(218, 225, 233);
        if (!isRadio && isChecked) {
            fill = RGB(17, 88, 137);
        }
    }
    if (isDisabled) {
        outline = RGB(190, 198, 206);
        fill = RGB(232, 236, 240);
        mark = RGB(190, 198, 206);
    } else if (!isRadio && isChecked) {
        fill = kColorAccent;
        mark = RGB(255, 255, 255);
    }

    HPEN pen = CreatePen(PS_SOLID, 1, outline);
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
    HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, brush));

    if (isRadio) {
        Ellipse(hdc, indicator.left, indicator.top, indicator.right, indicator.bottom);
        if (isChecked) {
            RECT dot = indicator;
            shrinkRect(dot, 4, 4);
            HBRUSH dotBrush = CreateSolidBrush(mark);
            HBRUSH oldDotBrush = static_cast<HBRUSH>(SelectObject(hdc, dotBrush));
            Ellipse(hdc, dot.left, dot.top, dot.right, dot.bottom);
            SelectObject(hdc, oldDotBrush);
            DeleteObject(dotBrush);
        }
    } else {
        Rectangle(hdc, indicator.left, indicator.top, indicator.right, indicator.bottom);
        if (isChecked) {
            HPEN checkPen = CreatePen(PS_SOLID, 2, mark);
            HPEN oldCheckPen = static_cast<HPEN>(SelectObject(hdc, checkPen));
            MoveToEx(hdc, indicator.left + 4, indicator.top + 10, nullptr);
            LineTo(hdc, indicator.left + 8, indicator.top + 14);
            LineTo(hdc, indicator.left + 15, indicator.top + 6);
            SelectObject(hdc, oldCheckPen);
            DeleteObject(checkPen);
        }
    }

    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);

    RECT textRect = rect;
    textRect.left += 28;
    wchar_t caption[160]{};
    GetWindowTextW(drawItem->hwndItem, caption, static_cast<int>(std::size(caption)));
    DrawTextW(hdc, caption, -1, &textRect, DT_VCENTER | DT_SINGLELINE | DT_LEFT);

    if (isFocused) {
        RECT focusRect = rect;
        shrinkRect(focusRect, 1, 1);
        DrawFocusRect(hdc, &focusRect);
    }
}

void MainWindow::drawListItem(const DRAWITEMSTRUCT* drawItem) {
    if (!drawItem) {
        return;
    }

    HDC hdc = drawItem->hDC;
    RECT rect = drawItem->rcItem;
    UINT itemId = drawItem->itemID;
    if (itemId == static_cast<UINT>(-1)) {
        const bool isAdapter = (drawItem->CtlID == IDC_CMB_ADAPTER);
        const bool isProcess = (drawItem->CtlID == IDC_CMB_PROCESS);
        HWND cmbHwnd = isAdapter ? m_cmbAdapter : (isProcess ? m_cmbProcess : m_cmbLanguage);
        int current = ComboBox_GetCurSel(cmbHwnd);
        if (current == CB_ERR) {
            // No selection — draw a visible bordered placeholder so the combo outline is always clear
            HBRUSH fillBrush = CreateSolidBrush(kColorInput);
            HPEN borderPen = CreatePen(PS_SOLID, 1, kColorBorder);
            HPEN oldP = static_cast<HPEN>(SelectObject(hdc, borderPen));
            HBRUSH oldB = static_cast<HBRUSH>(SelectObject(hdc, fillBrush));
            Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);
            SelectObject(hdc, oldB);
            SelectObject(hdc, oldP);
            DeleteObject(borderPen);
            DeleteObject(fillBrush);
            if (isAdapter) {
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, kColorMuted);
                SelectObject(hdc, m_fontUi);
                RECT textRect = rect;
                textRect.left += 8;
                DrawTextW(hdc, isChinese() ? L"(未检测到网卡)" : L"(no adapters found)",
                    -1, &textRect, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            }
            return;
        }
        itemId = static_cast<UINT>(current);
    }

    const bool selected = (drawItem->itemState & ODS_SELECTED) != 0;
    const bool focused = (drawItem->itemState & ODS_FOCUS) != 0;

    COLORREF background = selected ? kColorListSelected : kColorInput;
    COLORREF border = selected ? kColorListHoverBorder : kColorBorder;
    COLORREF text = kColorText;

    HBRUSH brush = CreateSolidBrush(background);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
    HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, brush));
    Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
    DeleteObject(brush);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text);
    SelectObject(hdc, m_fontUi);

    wchar_t textBuffer[256]{};
    if (drawItem->CtlID == IDC_CMB_ADAPTER) {
        ComboBox_GetLBText(m_cmbAdapter, static_cast<int>(itemId), textBuffer);
    } else if (drawItem->CtlID == IDC_CMB_PROCESS) {
        ComboBox_GetLBText(m_cmbProcess, static_cast<int>(itemId), textBuffer);
    } else {
        ComboBox_GetLBText(m_cmbLanguage, static_cast<int>(itemId), textBuffer);
    }

    RECT textRect = rect;
    textRect.left += 8;
    DrawTextW(hdc, textBuffer, -1, &textRect, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

    if (focused) {
        RECT focusRect = rect;
        shrinkRect(focusRect, 1, 1);
        DrawFocusRect(hdc, &focusRect);
    }
}

void MainWindow::toggleCheckbox(HWND control) {
    if (control == m_chkNetEnable) {
        m_settings.data.netMonEnabled = !m_settings.data.netMonEnabled;
    } else if (control == m_chkLockProcess) {
        m_settings.data.netLockProcessEnabled = !m_settings.data.netLockProcessEnabled;
    } else if (control == m_chkMinimizeToTray) {
        m_settings.data.minimizeToTray = !m_settings.data.minimizeToTray;
    } else {
        const UINT nextState = Button_GetCheck(control) == BST_CHECKED ? BST_UNCHECKED : BST_CHECKED;
        Button_SetCheck(control, nextState);
    }
    RedrawWindow(control, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
}

void MainWindow::setSelectedActionControl(int controlId) {
    switch (controlId) {
    case IDC_RADIO_REBOOT:
        m_settings.data.action = 1;
        break;
    case IDC_RADIO_SLEEP:
        m_settings.data.action = 2;
        break;
    default:
        m_settings.data.action = 0;
        break;
    }

    RedrawWindow(m_radioShutdown, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
    RedrawWindow(m_radioReboot, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
    RedrawWindow(m_radioSleep, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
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

void MainWindow::refreshProcessList() {
    const bool zh = isChinese();
    const int currentSelection = ComboBox_GetCurSel(m_cmbProcess);
    DWORD selectedPid = m_settings.data.netLockedProcessId;
    if (currentSelection != CB_ERR) {
        selectedPid = static_cast<DWORD>(ComboBox_GetItemData(m_cmbProcess, currentSelection));
    }

    auto top = m_netMonitor.topProcesses();
    ComboBox_ResetContent(m_cmbProcess);

    int selectedIndex = 0;
    int item = ComboBox_AddString(m_cmbProcess, zh ? L"自动（网卡总流量）" : L"Automatic (adapter total)");
    ComboBox_SetItemData(m_cmbProcess, item, static_cast<LPARAM>(0));

    for (size_t index = 0; index < top.size(); ++index) {
        const auto& process = top[index];
        std::wstringstream ss;
        ss << process.name << L" (PID " << process.pid << L") - "
           << formatRateText(process.estimatedBytesPerSecond)
           << (zh ? L"，连接数 " : L", conn ") << process.connectionCount;
        int processItem = ComboBox_AddString(m_cmbProcess, ss.str().c_str());
        ComboBox_SetItemData(m_cmbProcess, processItem, static_cast<LPARAM>(process.pid));
        if (process.pid == selectedPid) {
            selectedIndex = static_cast<int>(index) + 1;
        }
    }

    ComboBox_SetCurSel(m_cmbProcess, selectedIndex);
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
    ss << (zh ? L"监控速率：" : L"Monitored: ") << formatRateText(rate);

    if (m_settings.data.netLockProcessEnabled && m_settings.data.netLockedProcessId != 0) {
        ss << (zh ? L"（进程锁定 PID " : L" (process lock PID ")
           << m_settings.data.netLockedProcessId << L")";
    } else {
        ss << (zh ? L"（网卡总接收）" : L" (adapter receive)");
    }

    if (m_settings.data.netMonEnabled) {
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
    int totalSeconds = normalizeCountdownInputs(m_editHours, m_editMinutes, m_editSeconds);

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

    int selectedProcess = ComboBox_GetCurSel(m_cmbProcess);
    DWORD lockedPid = 0;
    if (selectedProcess != CB_ERR) {
        lockedPid = static_cast<DWORD>(ComboBox_GetItemData(m_cmbProcess, selectedProcess));
    }

    if (!m_settings.data.netLockProcessEnabled || lockedPid == 0) {
        m_settings.data.netLockedProcessId = 0;
    } else {
        m_settings.data.netLockedProcessId = lockedPid;
    }
    m_netMonitor.setLockedProcess(m_settings.data.netLockedProcessId, m_settings.data.netLockProcessEnabled);
}

void MainWindow::onToggleNetMonitor(bool enable) {
    m_settings.data.netMonEnabled = enable;
    onApplyNetMonitor();
    m_netMonitor.setEnabled(enable);
    if (isChinese()) {
        SetWindowTextW(m_lblStatus, enable ? L"已启用网卡监控触发。" : L"已关闭网卡监控触发。");
    } else {
        SetWindowTextW(m_lblStatus, enable ? L"Network-triggered action enabled." : L"Network-triggered action disabled.");
    }
}

void MainWindow::onActionChanged() {
    if (m_settings.data.action == 1) {
        SetWindowTextW(m_lblStatus, isChinese() ? L"动作已设置为重启。" : L"Action set to reboot.");
    } else if (m_settings.data.action == 2) {
        SetWindowTextW(m_lblStatus, isChinese() ? L"动作已设置为睡眠。" : L"Action set to sleep.");
    } else {
        SetWindowTextW(m_lblStatus, isChinese() ? L"动作已设置为关机。" : L"Action set to shutdown.");
    }
}

void MainWindow::onSaveSettings() {
    onApplyNetMonitor();

    m_settings.data.schedulerSeconds = normalizeCountdownInputs(m_editHours, m_editMinutes, m_editSeconds);
    m_settings.data.netThresholdKBps = getEditDouble(m_editThreshold, 10.0);
    m_settings.data.netDurationMinutes = getEditInt(m_editDuration, 1);
    if (m_settings.data.netDurationMinutes < 1) {
        m_settings.data.netDurationMinutes = 1;
    }
    int processSelection = ComboBox_GetCurSel(m_cmbProcess);
    if (processSelection != CB_ERR) {
        DWORD selectedPid = static_cast<DWORD>(ComboBox_GetItemData(m_cmbProcess, processSelection));
        m_settings.data.netLockedProcessId = m_settings.data.netLockProcessEnabled ? selectedPid : 0;
    }

    m_settings.data.language = ComboBox_GetCurSel(m_cmbLanguage) == 1 ? 1 : 0;

    int selected = ComboBox_GetCurSel(m_cmbAdapter);
    if (selected != CB_ERR) {
        m_settings.data.netAdapterIndex = static_cast<DWORD>(ComboBox_GetItemData(m_cmbAdapter, selected));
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
    m_nid.hIcon = static_cast<HICON>(LoadImageW(m_hInstance, MAKEINTRESOURCEW(IDI_TRAY), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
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
