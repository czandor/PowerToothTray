# PowerToothTray

Lightweight, native Windows 10/11 system tray utility for **one-click Windows Power Mode switching** and **quick Bluetooth audio connect/disconnect**, combined into a single split status icon.

No background webview, no UAC/admin prompt, single standalone `PowerToothTray.exe`.

![PowerToothTray 6-state split icons](docs/icons-preview.png)

## Features

- **6-state transparent split tray icon** (pixel-tuned for 16×16 up to 64×64 DPI):
  - **Left half — Windows Power Mode**:
    - Red lightning bolt: **Legjobb teljesítmény** (*Best Performance*)
    - Amber `=` bars: **Kiegyensúlyozott** (*Balanced*)
    - Green leaf: **Legjobb energiahatékonyság** (*Best Power Efficiency*)
  - **Right half — Bluetooth Audio**:
    - Grey Bluetooth outline: no Bluetooth audio device connected
    - Blue Bluetooth outline: at least one Bluetooth audio device connected
- **Two-section tray menu** (opens on either left-click or right-click, automatically localized to Windows UI language — Hungarian or English):
  1. **Windows Power Mode** — 3 radio-checked options to switch immediately between *Best Performance*, *Balanced*, and *Best Power Efficiency*. Automatically switches to the *Balanced* base power scheme when needed, and clearly indicates when Windows *Energy Saver* overrides manual selection.
  2. **Bluetooth Audio Devices** — paired Bluetooth audio devices with connection checkmarks; click any device to connect or disconnect it.
  3. **Start with Windows** toggle (`HKCU\...\Run`) and **Exit**.
- **Single-instance, DPI-aware & Explorer-restart resilient**:
  - Uses a per-session mutex so only one instance runs at a time.
  - Reloads tray icons automatically on runtime DPI/display scaling changes (`WM_DPICHANGED` / `WM_DISPLAYCHANGE`).
  - Automatically restores the tray icon if `explorer.exe` restarts (`TaskbarCreated`).
- **Live automatic sync & hover tooltip**:
  - Updates immediately at startup and reacts in real time to Windows audio endpoint notifications (`IMMNotificationClient`), effective power mode notifications (`PowerRegisterForEffectivePowerModeNotifications`), and AC/battery power events (`WM_POWERBROADCAST`) — even when changes happen in Windows Settings or when plugging/unplugging the charger.
  - Hovering over the tray icon displays the current Power Mode and Bluetooth connection status.

## Download & Run

1. Download the latest `PowerToothTray.exe` from the [Releases](https://github.com/czandor/PowerToothTray/releases) page.
2. Run `PowerToothTray.exe` — no installation or administrator privileges required.
3. *(Optional)* Enable **Start with Windows** (*Indítás a Windowsszal*) directly from the tray menu — no manual Startup folder setup needed.

## Menu Overview

```text
● Legjobb teljesítmény          (Best Performance)
  Kiegyensúlyozott              (Balanced)
  Legjobb energiahatékonyság    (Best Power Efficiency)
──────────────────────────────
✓ Sony WH-1000XM5               (click to disconnect)
  JBL Speaker                   (click to connect)
──────────────────────────────
✓ Indítás a Windowsszal         (Start with Windows)
  Kilépés                       (Exit)
```

## How It Works

- **Windows Power Mode (`ToothTray/PowerMode.h`)**: dynamically calls `PowerGetEffectiveOverlayScheme`, `PowerSetActiveOverlayScheme`, and `PowerRegisterForEffectivePowerModeNotifications` from `powrprof.dll` using the standard Windows 10/11 Power Mode overlay GUIDs:
  - Best Performance: `{ded574b5-45a0-4f42-8737-46345c09c238}`
  - Balanced: `{00000000-0000-0000-0000-000000000000}`
  - Best Power Efficiency: `{961cc777-2547-4f9d-8174-7d86181b8a7a}`
- **Bluetooth Audio (`ToothTray/BluetoothAudioDevices.*`)**: enumerates paired Bluetooth audio render endpoints via Windows Core Audio (`IMMDeviceEnumerator`) and device containers via WinRT `DeviceInformation`, then connects/disconnects directly through the driver's kernel streaming (`IKsControl` / `KSPROPSETID_BtAudio`) interface.

## Building from Source

Requires Windows 10/11 SDK and Visual Studio 2022 (`v143` C++20 toolset) with the `Microsoft.Windows.CppWinRT` and `Microsoft.Windows.ImplementationLibrary` (WIL) NuGet packages:

1. Open `ToothTray.sln` in Visual Studio 2022.
2. Restore NuGet packages.
3. Build **Release | x64**.

## Credits & License

Forked from [m2jean/ToothTray](https://github.com/m2jean/ToothTray) and extended with live connection status tracking, Windows Power Mode switching, a two-section menu, and custom 6-state split icons.

Licensed under the [BSD 2-Clause License](LICENSE.md).
