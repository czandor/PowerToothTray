// ToothTray.cpp : Defines the entry point for the application.
//

#include <unknwn.h>
#include "framework.h"
#include "ToothTray.h"
#include <array>
#include <memory>
#include <algorithm>
#include <atomic>
#include <string>
#include <winrt/base.h>

#include "debuglog.h"
#include "BluetoothAudioDevices.h"
#include "PowerMode.h"
#include "TrayIcon.h"
#include "ToothTrayMenu.h"

#define MAX_LOADSTRING 100

// Global Variables:
HINSTANCE hInst;                                // current instance
WCHAR szTitle[MAX_LOADSTRING];                  // The title bar text
WCHAR szWindowClass[MAX_LOADSTRING];            // the main window class name
constexpr UINT WM_TRAYICON = WM_APP;
constexpr UINT WM_AUDIO_CHANGED = WM_APP + 1;
constexpr UINT WM_POWER_MODE_CHANGED = WM_APP + 2;
constexpr UINT_PTR REFRESH_TIMER = 1;
constexpr UINT_PTR FALLBACK_POLL_TIMER = 2;
constexpr PCWSTR SINGLE_INSTANCE_MUTEX_NAME = L"Local\\PowerToothTray_SingleInstance";
UINT wmTaskbarCreated = 0;

BluetoothAudioDeviceEnumerator bluetoothAudioDeviceEmumerator;
ToothTrayMenu trayMenu;
TrayIcon trayIcon;
// Indexed by [static_cast<size_t>(PowerMode)][btConnected ? 1 : 0]
std::array<std::array<wil::unique_hicon, 2>, 3> trayIcons;
wil::com_ptr<IMMDeviceEnumerator> notificationEnumerator;
PowerModeApi::PowerModeNotifier powerModeNotifier;
PowerMode currentPowerMode = PowerMode::Balanced;
bool currentBtConnected = false;

constexpr UINT TrayIconResourceId(PowerMode mode, bool btConnected) noexcept {
    switch (mode) {
    case PowerMode::BestPerformance:
        return btConnected ? IDI_TRAY_PERF_ON : IDI_TRAY_PERF_OFF;
    case PowerMode::BestPowerEfficiency:
        return btConnected ? IDI_TRAY_ECO_ON : IDI_TRAY_ECO_OFF;
    case PowerMode::Balanced:
    default:
        return btConnected ? IDI_TRAY_BAL_ON : IDI_TRAY_BAL_OFF;
    }
}

bool LoadTrayIcons(HINSTANCE instance, int width, int height) {
    for (size_t m = 0; m < 3; ++m) {
        const PowerMode mode = static_cast<PowerMode>(m);
        for (int c = 0; c < 2; ++c) {
            const UINT resId = TrayIconResourceId(mode, c != 0);
            trayIcons[m][c].reset((HICON)LoadImageW(instance, MAKEINTRESOURCE(resId), IMAGE_ICON, width, height, 0));
            if (!trayIcons[m][c])
                return false;
        }
    }
    return true;
}

bool ReloadTrayIconsForDpi(HINSTANCE instance, UINT dpi) {
    using FnGetSystemMetricsForDpi = int(WINAPI*)(int, UINT);
    int cx = GetSystemMetrics(SM_CXSMICON);
    int cy = GetSystemMetrics(SM_CYSMICON);
    if (dpi > 0) {
        if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
            if (auto fn = reinterpret_cast<FnGetSystemMetricsForDpi>(GetProcAddress(user32, "GetSystemMetricsForDpi"))) {
                cx = fn(SM_CXSMICON, dpi);
                cy = fn(SM_CYSMICON, dpi);
            }
        }
    }
    return LoadTrayIcons(instance, cx, cy);
}

HICON SelectTrayIcon(PowerMode mode, bool btConnected) noexcept {
    const size_t idx = static_cast<size_t>(mode) < 3 ? static_cast<size_t>(mode) : 1;
    return trayIcons[idx][btConnected ? 1 : 0].get();
}

std::wstring BuildTooltip(PowerMode mode, bool btConnected, bool hungarian = PowerModeApi::IsHungarianUi()) {
    std::wstring tip = L"PowerToothTray \u2014 ";
    tip += PowerModeApi::PowerModeLabel(mode, hungarian);
    tip += PowerModeApi::BluetoothStatusSuffix(btConnected, hungarian);
    return tip;
}

// Audio callbacks run on a system thread. Only the window thread updates the UI.
struct AudioNotifications : winrt::implements<AudioNotifications, IMMNotificationClient> {
    explicit AudioNotifications(HWND window) : window(window) {}
    std::atomic<HWND> window;

    HRESULT Changed() noexcept {
        if (HWND target = window.load())
            PostMessageW(target, WM_AUDIO_CHANGED, 0, 0);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) noexcept override { return Changed(); }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) noexcept override { return Changed(); }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) noexcept override { return Changed(); }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) noexcept override { return Changed(); }
};
winrt::com_ptr<AudioNotifications> audioNotifications;

void ApplyTrayStatus(PowerMode mode, bool btConnected) {
    currentPowerMode = mode;
    currentBtConnected = btConnected;
    const std::wstring tip = BuildTooltip(mode, btConnected);
    trayIcon.Update(SelectTrayIcon(mode, btConnected), tip.c_str());
}

void UpdateTrayStatus(const std::vector<BluetoothConnector>& connectors, PowerMode mode) {
    const bool connected = std::any_of(connectors.begin(), connectors.end(),
        [](const BluetoothConnector& connector) { return connector.IsConnected(); });
    ApplyTrayStatus(mode, connected);
}

void RefreshStatus() noexcept {
    const PowerMode mode = PowerModeApi::GetCurrentPowerMode();
    try {
        UpdateTrayStatus(bluetoothAudioDeviceEmumerator.EnumerateAudioDevices(), mode);
    } catch (...) {
        DebugLog(L"Refreshing Bluetooth connection status failed.\r\n");
        ApplyTrayStatus(mode, currentBtConnected);
    }
}

void RefreshPowerModeOnly() noexcept {
    ApplyTrayStatus(PowerModeApi::GetCurrentPowerMode(), currentBtConnected);
}

// Forward declarations of functions included in this code module:
ATOM                MyRegisterClass(HINSTANCE hInstance);
BOOL                InitInstance(HINSTANCE, int);
LRESULT CALLBACK    WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK    About(HWND, UINT, WPARAM, LPARAM);

int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPWSTR    lpCmdLine,
                     _In_ int       nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    // Ensure only a single instance runs per Windows user session.
    wil::unique_handle singleInstanceMutex(CreateMutexW(nullptr, FALSE, SINGLE_INSTANCE_MUTEX_NAME));
    if (singleInstanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        return 0;
    }

    winrt::init_apartment();

    // Initialize global strings
    LoadStringW(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
    LoadStringW(hInstance, IDC_TOOTHTRAY, szWindowClass, MAX_LOADSTRING);
    MyRegisterClass(hInstance);

    // Perform application initialization:
    if (!InitInstance (hInstance, nCmdShow))
    {
        return FALSE;
    }

    MSG msg;

    // Main message loop:
    while (GetMessage(&msg, nullptr, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return (int) msg.wParam;
}

ATOM MyRegisterClass(HINSTANCE hInstance)
{
    WNDCLASSEXW wcex;

    wcex.cbSize = sizeof(WNDCLASSEX);

    wcex.style          = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc    = WndProc;
    wcex.cbClsExtra     = 0;
    wcex.cbWndExtra     = 0;
    wcex.hInstance      = hInstance;
    wcex.hIcon          = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_TOOTHTRAY));
    wcex.hCursor        = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground  = (HBRUSH)(COLOR_WINDOW+1);
    wcex.lpszMenuName   = MAKEINTRESOURCEW(IDC_TOOTHTRAY);
    wcex.lpszClassName  = szWindowClass;
    wcex.hIconSm        = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_SMALL));

    return RegisterClassExW(&wcex);
}

BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
   UNREFERENCED_PARAMETER(nCmdShow);
   hInst = hInstance; // Store instance handle in our global variable

   HWND hWnd = CreateWindowW(szWindowClass, szTitle, WS_OVERLAPPEDWINDOW,
      CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, nullptr, nullptr, hInstance, nullptr);

   if (!hWnd)
   {
      return FALSE;
   }

   wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

   if (!LoadTrayIcons(hInstance, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON))) {
       DestroyWindow(hWnd);
       return FALSE;
   }

   currentPowerMode = PowerModeApi::GetCurrentPowerMode();
   currentBtConnected = false;
   const std::wstring initialTip = BuildTooltip(currentPowerMode, currentBtConnected);
   trayIcon.Initialize(hWnd, SelectTrayIcon(currentPowerMode, currentBtConnected), 0, WM_TRAYICON, NULL, initialTip.c_str());

   HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
       __uuidof(IMMDeviceEnumerator), notificationEnumerator.put_void());
   if (SUCCEEDED(hr)) {
       audioNotifications = winrt::make_self<AudioNotifications>(hWnd);
       hr = notificationEnumerator->RegisterEndpointNotificationCallback(audioNotifications.get());
   }
   const bool powerNotifyOk = powerModeNotifier.Register(hWnd, WM_POWER_MODE_CHANGED);
   // Poll periodically if either Windows notification channel could not be registered.
   if (FAILED(hr) || !powerNotifyOk)
       SetTimer(hWnd, FALLBACK_POLL_TIMER, 2000, nullptr);

   RefreshStatus();

   UpdateWindow(hWnd);

   return TRUE;
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_COMMAND:
        {
            int commandId = LOWORD(wParam);
            switch (commandId)
            {
            case IDM_EXIT:
                DestroyWindow(hWnd);
                break;
            default:
                {
                    const MenuCommandResult result = trayMenu.TryHandleCommand(commandId);
                    if (result == MenuCommandResult::PowerModeChanged) {
                        RefreshPowerModeOnly();
                        SetTimer(hWnd, REFRESH_TIMER, 150, nullptr);
                        break;
                    }
                    if (result == MenuCommandResult::BluetoothToggled) {
                        SetTimer(hWnd, REFRESH_TIMER, 250, nullptr);
                        break;
                    }
                    if (result == MenuCommandResult::StartupToggled) {
                        break;
                    }
                }
                return DefWindowProc(hWnd, message, wParam, lParam);
            }
        }
        break;
    case WM_DPICHANGED:
        if (ReloadTrayIconsForDpi(hInst, HIWORD(wParam)))
            ApplyTrayStatus(currentPowerMode, currentBtConnected);
        break;
    case WM_DISPLAYCHANGE:
        if (ReloadTrayIconsForDpi(hInst, 0))
            ApplyTrayStatus(currentPowerMode, currentBtConnected);
        break;
    case WM_AUDIO_CHANGED:
        SetTimer(hWnd, REFRESH_TIMER, 150, nullptr);
        break;
    case WM_POWER_MODE_CHANGED:
        RefreshPowerModeOnly();
        break;
    case WM_POWERBROADCAST:
        if (wParam == PBT_APMPOWERSTATUSCHANGE || wParam == PBT_POWERSETTINGCHANGE)
            RefreshPowerModeOnly();
        break;
    case WM_TIMER:
        if (wParam == REFRESH_TIMER || wParam == FALLBACK_POLL_TIMER) {
            if (wParam == REFRESH_TIMER)
                KillTimer(hWnd, REFRESH_TIMER);
            RefreshStatus();
        }
        break;
    case WM_DESTROY:
        KillTimer(hWnd, REFRESH_TIMER);
        KillTimer(hWnd, FALLBACK_POLL_TIMER);
        powerModeNotifier.Unregister();
        if (audioNotifications) {
            audioNotifications->window.store(nullptr);
            if (notificationEnumerator)
                notificationEnumerator->UnregisterEndpointNotificationCallback(audioNotifications.get());
        }
        audioNotifications = nullptr;
        notificationEnumerator.reset();
        trayIcon.Uninitialize();
        for (auto& modeIcons : trayIcons) {
            modeIcons[0].reset();
            modeIcons[1].reset();
        }
        PostQuitMessage(0);
        break;
    default:
        if (wmTaskbarCreated != 0 && message == wmTaskbarCreated) {
            const std::wstring tip = BuildTooltip(currentPowerMode, currentBtConnected);
            trayIcon.Reinitialize(SelectTrayIcon(currentPowerMode, currentBtConnected), tip.c_str());
            RefreshStatus();
            break;
        }

        WORD event;
        if (trayIcon.HandleMessage(message, lParam, &event)) {
            if (event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT) {
                const PowerMode mode = PowerModeApi::GetCurrentPowerMode();
                std::vector<BluetoothConnector> connectors;
                try {
                    connectors = bluetoothAudioDeviceEmumerator.EnumerateAudioDevices();
                    UpdateTrayStatus(connectors, mode);
                } catch (...) {
                    DebugLog(L"Enumerating Bluetooth audio devices failed while opening menu.\r\n");
                    ApplyTrayStatus(mode, currentBtConnected);
                }
                trayMenu.BuildMenu(connectors, mode);
                trayMenu.ShowPopupMenu(hWnd, wParam);
            }
            break;
        }

        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}
