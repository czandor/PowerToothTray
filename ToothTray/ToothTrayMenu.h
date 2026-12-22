#pragma once

#include "framework.h"
#include "resource.h"

#include <vector>
#include <unordered_map>

#include "BluetoothAudioDevices.h"
#include "PowerMode.h"

enum class MenuCommandResult {
    NotHandled,
    PowerModeChanged,
    BluetoothToggled,
    StartupToggled,
};

class ToothTrayMenu {
public:
    ToothTrayMenu() : m_handle(nullptr) {}

    void BuildMenu(std::vector<BluetoothConnector>& connectors, PowerMode currentPowerMode);

    void ShowPopupMenu(HWND hwnd, WPARAM mousPosWParam);

    MenuCommandResult TryHandleCommand(int commandId);
private:
    struct MenuData {
        unsigned int menuId;
        std::wstring menuText;
        BluetoothConnector pConnector;
        MenuData(unsigned int menuId, BluetoothConnector&& pConnector)
            : menuId(menuId), menuText(pConnector.DeviceName()), pConnector(std::move(pConnector)) {}
    };

    wil::unique_hmenu m_handle;
    std::unordered_map<unsigned int, MenuData> m_menuData;

    MENUITEMINFOW AddMenuItem(UINT id, UINT position, LPCWSTR pText, bool checked, bool radio = false, bool enabled = true);
    void InsertSeparator(UINT position);
};