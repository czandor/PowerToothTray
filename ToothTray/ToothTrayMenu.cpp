#include "ToothTrayMenu.h"

#include <unordered_map>
#include <windowsx.h>

#include "debuglog.h"

void ToothTrayMenu::BuildMenu(std::vector<BluetoothConnector>& connectors, PowerMode currentPowerMode) {
    m_handle.reset(CreatePopupMenu());
    m_menuData.clear();

    UINT menuPosition = 0;

    // Block 1: Windows Power Mode (3 selectable options; greyed out while Energy Saver overrides)
    const bool energySaver = PowerModeApi::IsEnergySaverActive();
    AddMenuItem(
        IDM_POWER_PERFORMANCE,
        menuPosition++,
        PowerModeApi::PowerModeLabel(PowerMode::BestPerformance),
        !energySaver && currentPowerMode == PowerMode::BestPerformance,
        true,
        !energySaver);
    AddMenuItem(
        IDM_POWER_BALANCED,
        menuPosition++,
        PowerModeApi::PowerModeLabel(PowerMode::Balanced),
        !energySaver && currentPowerMode == PowerMode::Balanced,
        true,
        !energySaver);
    AddMenuItem(
        IDM_POWER_EFFICIENCY,
        menuPosition++,
        PowerModeApi::PowerModeLabel(PowerMode::BestPowerEfficiency),
        energySaver || currentPowerMode == PowerMode::BestPowerEfficiency,
        true,
        !energySaver);
    if (energySaver) {
        AddMenuItem(0, menuPosition++, PowerModeApi::EnergySaverActiveLabel(), false, false, false);
    }

    InsertSeparator(menuPosition++);

    // Block 2: Bluetooth Audio Devices
    unsigned int btIndex = 0;
    if (connectors.empty()) {
        AddMenuItem(0, menuPosition++, PowerModeApi::NoBluetoothDevicesLabel(), false, false, false);
    } else {
        for (std::vector<BluetoothConnector>::iterator ite = connectors.begin(); ite != connectors.end(); ++ite, ++btIndex, ++menuPosition) {
            unsigned int currentMenuItemId = IDM_BLUETOOTH_AUDIO_BASE + btIndex + 1;
            std::pair<std::unordered_map<unsigned int, MenuData>::iterator, bool> pair =
                m_menuData.emplace(std::piecewise_construct, std::forward_as_tuple(currentMenuItemId), std::forward_as_tuple(currentMenuItemId, std::move(*ite)));

            LPCWSTR deviceName = (*(pair.first)).second.menuText.c_str();
            bool checked = (*(pair.first)).second.pConnector.IsConnected();

            DebugLogl(DebugLogStream{} << L"Showing device: " << deviceName << L", connected: " << checked);

            AddMenuItem(currentMenuItemId, menuPosition, deviceName, checked);
        }
    }

    InsertSeparator(menuPosition++);
    AddMenuItem(IDM_START_WITH_WINDOWS, menuPosition++, PowerModeApi::StartWithWindowsLabel(), PowerModeApi::IsStartWithWindowsEnabled());
    AddMenuItem(IDM_EXIT, menuPosition, PowerModeApi::ExitMenuLabel(), false);
}

void ToothTrayMenu::ShowPopupMenu(HWND hwnd, WPARAM mousPosWParam) {
    int x = GET_X_LPARAM(mousPosWParam);
    int y = GET_Y_LPARAM(mousPosWParam);

    // https://docs.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-trackpopupmenuex
    // To display a context menu for a notification icon, the current window must be the foreground window before the application calls TrackPopupMenu or TrackPopupMenuEx.
    // Otherwise, the menu will not disappear when the user clicks outside of the menu or the window that created the menu (if it is visible).
    // If the current window is a child window, you must set the (top-level) parent window as the foreground window.
    SetForegroundWindow(hwnd);

    TrackPopupMenuEx(m_handle.get(), TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_LEFTBUTTON, x, y, hwnd, NULL);
}

MenuCommandResult ToothTrayMenu::TryHandleCommand(int commandId) {
    switch (commandId) {
    case IDM_POWER_PERFORMANCE:
        PowerModeApi::SetPowerMode(PowerMode::BestPerformance);
        return MenuCommandResult::PowerModeChanged;
    case IDM_POWER_BALANCED:
        PowerModeApi::SetPowerMode(PowerMode::Balanced);
        return MenuCommandResult::PowerModeChanged;
    case IDM_POWER_EFFICIENCY:
        PowerModeApi::SetPowerMode(PowerMode::BestPowerEfficiency);
        return MenuCommandResult::PowerModeChanged;
    case IDM_START_WITH_WINDOWS:
        PowerModeApi::SetStartWithWindowsEnabled(!PowerModeApi::IsStartWithWindowsEnabled());
        return MenuCommandResult::StartupToggled;
    default:
        break;
    }

    std::unordered_map<unsigned int, MenuData>::iterator pMenuData = m_menuData.find((unsigned int)commandId);
    if (pMenuData == m_menuData.end())
        return MenuCommandResult::NotHandled;

    MenuData& menuData = (*pMenuData).second;
    if (menuData.pConnector.IsConnected())
        menuData.pConnector.Disconnect();
    else
        menuData.pConnector.Connect();

    return MenuCommandResult::BluetoothToggled;
}

MENUITEMINFOW ToothTrayMenu::AddMenuItem(UINT id, UINT position, LPCWSTR pText, bool checked, bool radio, bool enabled) {
    MENUITEMINFOW menuItem{ sizeof(MENUITEMINFOW) };
    menuItem.fMask = MIIM_ID | MIIM_FTYPE | MIIM_STRING | MIIM_STATE;
    menuItem.fType = MFT_STRING | (radio ? MFT_RADIOCHECK : 0);
    menuItem.fState = (enabled ? MFS_ENABLED : MFS_DISABLED) | (checked ? MFS_CHECKED : MFS_UNCHECKED);
    menuItem.wID = id;
    menuItem.dwTypeData = const_cast<LPWSTR>(pText);
    ::InsertMenuItemW(m_handle.get(), position, TRUE, &menuItem);

    return menuItem;
}

void ToothTrayMenu::InsertSeparator(UINT position) {
    MENUITEMINFOW sep{ sizeof(MENUITEMINFOW) };
    sep.fMask = MIIM_FTYPE;
    sep.fType = MFT_SEPARATOR;
    ::InsertMenuItemW(m_handle.get(), position, TRUE, &sep);
}
