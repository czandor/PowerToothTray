#pragma once

#include <Windows.h>
#include <atomic>
#include <cstddef>
#include <string>

enum class PowerMode : size_t {
    BestPerformance = 0,
    Balanced = 1,
    BestPowerEfficiency = 2,
};

namespace PowerModeApi {

// Windows 10/11 Power Mode overlay GUIDs (powrprof.dll)
inline constexpr GUID kGuidBestPerformance = {
    0xded574b5, 0x45a0, 0x4f42, { 0x87, 0x37, 0x46, 0x34, 0x5c, 0x09, 0xc2, 0x38 }
};
inline constexpr GUID kGuidBalanced = {
    0x00000000, 0x0000, 0x0000, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }
};
inline constexpr GUID kGuidBestEfficiency = {
    0x961cc777, 0x2547, 0x4f9d, { 0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a }
};
// Classic Windows Balanced power scheme GUID (required base scheme for overlays)
inline constexpr GUID kGuidBalancedScheme = {
    0x381b4222, 0xf694, 0x41f0, { 0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e }
};
// Older Windows 10 overlay / legacy scheme fallbacks
inline constexpr GUID kGuidBetterBatteryLegacy = {
    0x3af9b8d9, 0x7c97, 0x431d, { 0xad, 0x78, 0x34, 0xa8, 0xbf, 0xea, 0x43, 0x9f }
};
inline constexpr GUID kGuidHighPerfLegacy = {
    0x8c5e7fda, 0xe8bf, 0x4a96, { 0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c }
};
inline constexpr GUID kGuidPowerSaverLegacy = {
    0xa1841308, 0x3541, 0x4fab, { 0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a }
};

using FnPowerGetEffectiveOverlayScheme = DWORD(WINAPI*)(GUID* EffectiveOverlayGuid);
using FnPowerGetActualOverlayScheme = DWORD(WINAPI*)(GUID* ActualOverlayGuid);
using FnPowerSetActiveOverlayScheme = DWORD(WINAPI*)(const GUID* OverlaySchemeGuid);
using FnPowerGetActiveScheme = DWORD(WINAPI*)(HKEY UserRootPowerKey, GUID** ActivePolicyGuid);
using FnPowerSetActiveScheme = DWORD(WINAPI*)(HKEY UserRootPowerKey, const GUID* SchemeGuid);
using EffectivePowerModeCallback = VOID(CALLBACK*)(int Mode, VOID* Context);
using FnPowerRegisterEffectivePowerMode = HRESULT(WINAPI*)(
    ULONG Version,
    EffectivePowerModeCallback Callback,
    VOID* Context,
    VOID** RegistrationHandle);
using FnPowerUnregisterEffectivePowerMode = HRESULT(WINAPI*)(VOID* RegistrationHandle);

inline HMODULE GetPowrProf() noexcept {
    static HMODULE module = LoadLibraryW(L"powrprof.dll");
    return module;
}

inline PowerMode MapOverlayGuidToPowerMode(const GUID& guid) noexcept {
    if (IsEqualGUID(guid, kGuidBestPerformance) || IsEqualGUID(guid, kGuidHighPerfLegacy))
        return PowerMode::BestPerformance;
    if (IsEqualGUID(guid, kGuidBestEfficiency) ||
        IsEqualGUID(guid, kGuidBetterBatteryLegacy) ||
        IsEqualGUID(guid, kGuidPowerSaverLegacy))
        return PowerMode::BestPowerEfficiency;
    return PowerMode::Balanced;
}

inline const GUID& PowerModeToOverlayGuid(PowerMode mode) noexcept {
    switch (mode) {
    case PowerMode::BestPerformance:
        return kGuidBestPerformance;
    case PowerMode::BestPowerEfficiency:
        return kGuidBestEfficiency;
    case PowerMode::Balanced:
    default:
        return kGuidBalanced;
    }
}

inline bool IsHungarianUi() noexcept {
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_HUNGARIAN;
}

inline const wchar_t* PowerModeLabel(PowerMode mode, bool hungarian = IsHungarianUi()) noexcept {
    if (hungarian) {
        switch (mode) {
        case PowerMode::BestPerformance:
            return L"Legjobb teljes\u00EDtm\u00E9ny";
        case PowerMode::BestPowerEfficiency:
            return L"Legjobb energiahat\u00E9konys\u00E1g";
        case PowerMode::Balanced:
        default:
            return L"Kiegyens\u00FAlyozott";
        }
    }
    switch (mode) {
    case PowerMode::BestPerformance:
        return L"Best Performance";
    case PowerMode::BestPowerEfficiency:
        return L"Best Power Efficiency";
    case PowerMode::Balanced:
    default:
        return L"Balanced";
    }
}

inline const wchar_t* NoBluetoothDevicesLabel(bool hungarian = IsHungarianUi()) noexcept {
    return hungarian ? L"(Nincs Bluetooth audio eszk\u00F6z)" : L"(No Bluetooth audio devices)";
}

inline const wchar_t* ExitMenuLabel(bool hungarian = IsHungarianUi()) noexcept {
    return hungarian ? L"Kil\u00E9p\u00E9s" : L"Exit";
}

inline const wchar_t* BluetoothStatusSuffix(bool connected, bool hungarian = IsHungarianUi()) noexcept {
    if (hungarian)
        return connected ? L" | BT: csatlakozva" : L" | BT: nincs csatlakozva";
    return connected ? L" | BT: connected" : L" | BT: disconnected";
}

inline const wchar_t* EnergySaverActiveLabel(bool hungarian = IsHungarianUi()) noexcept {
    return hungarian ? L"(Energiatakar\u00E9kos m\u00F3d akt\u00EDv)" : L"(Energy Saver active)";
}

inline const wchar_t* StartWithWindowsLabel(bool hungarian = IsHungarianUi()) noexcept {
    return hungarian ? L"Ind\u00EDt\u00E1s a Windowsszal" : L"Start with Windows";
}

inline bool IsEnergySaverActive() noexcept {
    SYSTEM_POWER_STATUS status{};
    return GetSystemPowerStatus(&status) && status.SystemStatusFlag != 0;
}

inline PowerMode GetCurrentPowerMode() noexcept {
    if (IsEnergySaverActive())
        return PowerMode::BestPowerEfficiency;

    HMODULE mod = GetPowrProf();
    if (!mod)
        return PowerMode::Balanced;

    GUID guid = kGuidBalanced;
    if (auto fn = reinterpret_cast<FnPowerGetEffectiveOverlayScheme>(
            GetProcAddress(mod, "PowerGetEffectiveOverlayScheme"))) {
        if (fn(&guid) == ERROR_SUCCESS)
            return MapOverlayGuidToPowerMode(guid);
    }
    if (auto fn = reinterpret_cast<FnPowerGetActualOverlayScheme>(
            GetProcAddress(mod, "PowerGetActualOverlayScheme"))) {
        if (fn(&guid) == ERROR_SUCCESS)
            return MapOverlayGuidToPowerMode(guid);
    }
    return PowerMode::Balanced;
}

inline bool SetPowerMode(PowerMode mode) noexcept {
    HMODULE mod = GetPowrProf();
    if (!mod)
        return false;

    // Power Mode overlays require the Balanced base power scheme.
    if (auto getScheme = reinterpret_cast<FnPowerGetActiveScheme>(GetProcAddress(mod, "PowerGetActiveScheme"))) {
        GUID* activeScheme = nullptr;
        if (getScheme(nullptr, &activeScheme) == ERROR_SUCCESS && activeScheme) {
            const bool isBalancedBase = IsEqualGUID(*activeScheme, kGuidBalancedScheme) != 0;
            LocalFree(activeScheme);
            if (!isBalancedBase) {
                if (auto setScheme = reinterpret_cast<FnPowerSetActiveScheme>(GetProcAddress(mod, "PowerSetActiveScheme"))) {
                    setScheme(nullptr, &kGuidBalancedScheme);
                }
            }
        }
    }

    auto fn = reinterpret_cast<FnPowerSetActiveOverlayScheme>(
        GetProcAddress(mod, "PowerSetActiveOverlayScheme"));
    if (!fn)
        return false;

    const GUID& target = PowerModeToOverlayGuid(mode);
    return fn(&target) == ERROR_SUCCESS;
}

constexpr PCWSTR kRunRegistrySubKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr PCWSTR kRunRegistryValueName = L"PowerToothTray";

inline bool IsStartWithWindowsEnabled() noexcept {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegistrySubKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    DWORD type = 0;
    DWORD size = 0;
    const LONG rc = RegQueryValueExW(key, kRunRegistryValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > sizeof(wchar_t);
}

inline bool SetStartWithWindowsEnabled(bool enable) noexcept {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegistrySubKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return false;

    LONG rc = ERROR_SUCCESS;
    if (enable) {
        wchar_t exePath[MAX_PATH]{};
        const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) {
            RegCloseKey(key);
            return false;
        }
        std::wstring quoted = L"\"";
        quoted.append(exePath, len);
        quoted.push_back(L'"');
        rc = RegSetValueExW(
            key,
            kRunRegistryValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(quoted.c_str()),
            static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(key, kRunRegistryValueName);
        if (rc == ERROR_FILE_NOT_FOUND)
            rc = ERROR_SUCCESS;
    }

    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

class PowerModeNotifier {
public:
    ~PowerModeNotifier() {
        Unregister();
    }

    bool Register(HWND targetWindow, UINT notifyMessage) noexcept {
        Unregister();
        HMODULE mod = GetPowrProf();
        if (!mod)
            return false;

        auto regFn = reinterpret_cast<FnPowerRegisterEffectivePowerMode>(
            GetProcAddress(mod, "PowerRegisterForEffectivePowerModeNotifications"));
        if (!regFn)
            return false;

        m_window.store(targetWindow);
        m_message = notifyMessage;

        // Try EFFECTIVE_POWER_MODE_V2 (2), then fall back to V1 (1).
        HRESULT hr = regFn(2, &OnPowerModeChanged, this, &m_handle);
        if (FAILED(hr))
            hr = regFn(1, &OnPowerModeChanged, this, &m_handle);
        if (FAILED(hr)) {
            m_window.store(nullptr);
            m_handle = nullptr;
            return false;
        }
        return true;
    }

    void Unregister() noexcept {
        m_window.store(nullptr);
        if (!m_handle)
            return;
        if (HMODULE mod = GetPowrProf()) {
            if (auto unregFn = reinterpret_cast<FnPowerUnregisterEffectivePowerMode>(
                    GetProcAddress(mod, "PowerUnregisterFromEffectivePowerModeNotifications"))) {
                unregFn(m_handle);
            }
        }
        m_handle = nullptr;
    }

private:
    static VOID CALLBACK OnPowerModeChanged(int /*Mode*/, VOID* Context) noexcept {
        auto* self = static_cast<PowerModeNotifier*>(Context);
        if (!self)
            return;
        if (HWND target = self->m_window.load())
            PostMessageW(target, self->m_message, 0, 0);
    }

    std::atomic<HWND> m_window{ nullptr };
    UINT m_message = 0;
    VOID* m_handle = nullptr;
};

} // namespace PowerModeApi
