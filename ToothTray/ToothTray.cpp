// ToothTray.cpp : Defines the entry point for the application.
//

#include <unknwn.h>
#include "framework.h"
#include "ToothTray.h"
#include <memory>
#include <algorithm>
#include <atomic>
#include <winrt/base.h>

#include "debuglog.h"
#include "BluetoothAudioDevices.h"
#include "TrayIcon.h"
#include "ToothTrayMenu.h"

#define MAX_LOADSTRING 100

// Global Variables:
HINSTANCE hInst;                                // current instance
WCHAR szTitle[MAX_LOADSTRING];                  // The title bar text
WCHAR szWindowClass[MAX_LOADSTRING];            // the main window class name
constexpr UINT WM_TRAYICON = WM_APP;
constexpr UINT WM_AUDIO_CHANGED = WM_APP + 1;
constexpr UINT_PTR REFRESH_TIMER = 1;

BluetoothAudioDeviceEnumerator bluetoothAudioDeviceEmumerator;
ToothTrayMenu trayMenu;
TrayIcon trayIcon;
wil::unique_hicon disconnectedIcon;
wil::unique_hicon connectedIcon;
wil::com_ptr<IMMDeviceEnumerator> notificationEnumerator;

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

HICON CreateConnectedIcon(HICON original) {
    ICONINFO info{};
    if (!GetIconInfo(original, &info))
        return nullptr;
    wil::unique_hbitmap color(info.hbmColor);
    wil::unique_hbitmap mask(info.hbmMask);
    BITMAP bitmap{};
    if (!color || !GetObjectW(color.get(), sizeof(bitmap), &bitmap))
        return nullptr;

    BITMAPINFO format{};
    format.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    format.bmiHeader.biWidth = bitmap.bmWidth;
    format.bmiHeader.biHeight = -bitmap.bmHeight;
    format.bmiHeader.biPlanes = 1;
    format.bmiHeader.biBitCount = 32;
    format.bmiHeader.biCompression = BI_RGB;
    std::vector<DWORD> pixels(bitmap.bmWidth * bitmap.bmHeight);
    HDC dc = GetDC(nullptr);
    const bool read = GetDIBits(dc, color.get(), 0, bitmap.bmHeight, pixels.data(), &format, DIB_RGB_COLORS) != 0;
    if (!read) {
        ReleaseDC(nullptr, dc);
        return nullptr;
    }
    for (DWORD& pixel : pixels) {
        const DWORD alpha = pixel >> 24;
        if (!alpha)
            continue;
        const DWORD r = (pixel >> 16) & 255;
        const DWORD g = (pixel >> 8) & 255;
        const DWORD b = pixel & 255;
        // Preserve pure white details and transparency; smoothly recolor the blue body and its AA edges to green.
        if (r >= 250 && g >= 250 && b >= 250)
            continue;
        const DWORD white = (std::min)(r, (std::min)(g, b));
        const DWORD nr = (32 * (255 - white) + 255 * white + 127) / 255;
        const DWORD ng = (185 * (255 - white) + 255 * white + 127) / 255;
        const DWORD nb = (64 * (255 - white) + 255 * white + 127) / 255;
        pixel = (alpha << 24) | (nr << 16) | (ng << 8) | nb;
    }
    const bool written = SetDIBits(dc, color.get(), 0, bitmap.bmHeight, pixels.data(), &format, DIB_RGB_COLORS) != 0;
    ReleaseDC(nullptr, dc);
    return written ? CreateIconIndirect(&info) : nullptr;
}

void UpdateConnectionIcon(const std::vector<BluetoothConnector>& connectors) {
    const bool connected = std::any_of(connectors.begin(), connectors.end(),
        [](const BluetoothConnector& connector) { return connector.IsConnected(); });
    trayIcon.Update(connected ? connectedIcon.get() : disconnectedIcon.get());
}

void RefreshConnectionIcon() noexcept {
    try {
        UpdateConnectionIcon(bluetoothAudioDeviceEmumerator.EnumerateAudioDevices());
    } catch (...) {
        DebugLog(L"Refreshing Bluetooth connection status failed.\r\n");
    }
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

    // TODO: Place code here.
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

//
//  FUNCTION: MyRegisterClass()
//
//  PURPOSE: Registers the window class.
//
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

//
//   FUNCTION: InitInstance(HINSTANCE, int)
//
//   PURPOSE: Saves instance handle and creates main window
//
//   COMMENTS:
//
//        In this function, we save the instance handle in a global variable and
//        create and display the main program window.
//
BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
   hInst = hInstance; // Store instance handle in our global variable

   HWND hWnd = CreateWindowW(szWindowClass, szTitle, WS_OVERLAPPEDWINDOW,
      CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, nullptr, nullptr, hInstance, nullptr);

   if (!hWnd)
   {
      return FALSE;
   }

   //bluetoothRadio = BluetoothRadio::FindFirst();
   //bluetoothRadio.RegisterDeviceChange(hWnd);
   //watcher = std::make_unique<BluetoothDeviceWatcher>();
   //watcher->Start();

   disconnectedIcon.reset((HICON)LoadImageW(hInstance, MAKEINTRESOURCE(IDI_TOOTHTRAY), IMAGE_ICON,
       GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
   connectedIcon.reset(CreateConnectedIcon(disconnectedIcon.get()));
   if (!disconnectedIcon || !connectedIcon) {
       DestroyWindow(hWnd);
       return FALSE;
   }
   trayIcon.Initialize(hWnd, disconnectedIcon.get(), 0, WM_TRAYICON, NULL);

   HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
       __uuidof(IMMDeviceEnumerator), notificationEnumerator.put_void());
   if (SUCCEEDED(hr)) {
       audioNotifications = winrt::make_self<AudioNotifications>(hWnd);
       hr = notificationEnumerator->RegisterEndpointNotificationCallback(audioNotifications.get());
   }
   // Retry periodically if Windows cannot register audio notifications.
   if (FAILED(hr))
       SetTimer(hWnd, REFRESH_TIMER + 1, 2000, nullptr);
   RefreshConnectionIcon();

   //ShowWindow(hWnd, nCmdShow);
   UpdateWindow(hWnd);

   return TRUE;
}


//
//  FUNCTION: WndProc(HWND, UINT, WPARAM, LPARAM)
//
//  PURPOSE: Processes messages for the main window.
//
//  WM_COMMAND  - process the application menu
//  WM_PAINT    - Paint the main window
//  WM_DESTROY  - post a quit message and return
//
//
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_COMMAND:
        {
            int commandId = LOWORD(wParam);
            // Parse the menu selections:
            switch (commandId)
            {
            case IDM_EXIT:
                DestroyWindow(hWnd);
                break;
            default:
                if (trayMenu.TryHandleCommand(commandId)) {
                    SetTimer(hWnd, REFRESH_TIMER, 250, nullptr);
                    break;
                }

                return DefWindowProc(hWnd, message, wParam, lParam);
            }
        }
        break;
    case WM_AUDIO_CHANGED:
        SetTimer(hWnd, REFRESH_TIMER, 150, nullptr);
        break;
    case WM_TIMER:
        if (wParam == REFRESH_TIMER || wParam == REFRESH_TIMER + 1) {
            if (wParam == REFRESH_TIMER)
                KillTimer(hWnd, REFRESH_TIMER);
            RefreshConnectionIcon();
        }
        break;
    case WM_DESTROY:
        KillTimer(hWnd, REFRESH_TIMER);
        KillTimer(hWnd, REFRESH_TIMER + 1);
        if (audioNotifications) {
            audioNotifications->window.store(nullptr);
            if (notificationEnumerator)
                notificationEnumerator->UnregisterEndpointNotificationCallback(audioNotifications.get());
        }
        audioNotifications = nullptr;
        notificationEnumerator.reset();
        trayIcon.Uninitialize();
        connectedIcon.reset();
        disconnectedIcon.reset();
        PostQuitMessage(0);
        break;
    //case WM_DEVICECHANGE:
    //    BluetoothRadio::HandleDeviceChangeMessage(wParam, lParam);
    //    break;
    default:
        WORD event;
        if (trayIcon.HandleMessage(message, lParam, &event)) {
            if (event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT) {
                std::vector<BluetoothConnector> connectors = bluetoothAudioDeviceEmumerator.EnumerateAudioDevices();
                UpdateConnectionIcon(connectors);
                trayMenu.BuildMenu(connectors);
                trayMenu.ShowPopupMenu(hWnd, wParam);
            }
            break;
        }

        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}
