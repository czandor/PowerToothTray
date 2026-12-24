#include <Unknwn.h>
#include "framework.h"
#include "BluetoothAudioDevices.h"

#include <combaseapi.h>
#include <wil/resource.h>
#include <mmdeviceapi.h>
#include <Functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <cwchar>

#include "DeviceContainerEnumerator.h"
#include "debuglog.h"

namespace {

bool SupportsBtAudioProperty(IKsControl* ksControl) noexcept {
    if (!ksControl)
        return false;
    for (ULONG propId : { KSPROPERTY_ONESHOT_RECONNECT, KSPROPERTY_ONESHOT_DISCONNECT }) {
        KSPROPERTY prop{};
        prop.Set = KSPROPSETID_BtAudio;
        prop.Id = propId;
        prop.Flags = KSPROPERTY_TYPE_BASICSUPPORT;
        DWORD supportFlags = 0;
        ULONG bytesReturned = 0;
        if (SUCCEEDED(ksControl->KsProperty(&prop, sizeof(prop), &supportFlags, sizeof(supportFlags), &bytesReturned)) &&
            (supportFlags & KSPROPERTY_TYPE_GET) != 0) {
            return true;
        }
    }
    return false;
}

bool HasClassicBluetoothPrefix(std::wstring_view deviceId) noexcept {
    constexpr std::wstring_view prefix = LR"({2}.\\?\bth)";
    return deviceId.size() >= prefix.size() && _wcsnicmp(deviceId.data(), prefix.data(), prefix.size()) == 0;
}

wil::com_ptr<IKsControl> TryActivateBtAudioControl(
    IMMDeviceEnumerator* enumerator,
    LPCWSTR filterDeviceId,
    bool allowPrefixFallback) {
    if (!enumerator || !filterDeviceId)
        return {};
    wil::com_ptr<IMMDevice> filterDevice;
    if (FAILED(enumerator->GetDevice(filterDeviceId, filterDevice.put())))
        return {};
    wil::com_ptr<IKsControl> ksControl;
    if (FAILED(filterDevice->Activate(__uuidof(IKsControl), CLSCTX_ALL, NULL, ksControl.put_void())))
        return {};
    if (SupportsBtAudioProperty(ksControl.get()) ||
        (allowPrefixFallback && HasClassicBluetoothPrefix(filterDeviceId))) {
        return ksControl;
    }
    return {};
}

// Find the KS filter implementing KSPROPSETID_BtAudio for an audio endpoint.
// Supports both Microsoft BTHENUM/BTHHFENUM and OEM sideband/offload drivers
// such as Intel Smart Sound Technology for Bluetooth Audio (INTELAUDIO\...).
wil::com_ptr<IKsControl> FindBtAudioControlForTopology(
    IMMDeviceEnumerator* enumerator,
    IDeviceTopology* otherTopology,
    LPCWSTR otherDeviceId,
    LPCWSTR endpointDeviceId) {
    if (auto direct = TryActivateBtAudioControl(enumerator, otherDeviceId, true))
        return direct;

    if (!otherTopology)
        return {};

    // Some offload/sideband audio drivers expose KSPROPSETID_BtAudio on an adjacent
    // topology/wave filter one hop away from the endpoint's immediate topology filter.
    UINT subConnectorCount = 0;
    if (FAILED(otherTopology->GetConnectorCount(&subConnectorCount)))
        return {};

    for (UINT j = 0; j < subConnectorCount; ++j) {
        wil::com_ptr<IConnector> subConnector;
        if (FAILED(otherTopology->GetConnector(j, subConnector.put())))
            continue;
        wil::com_ptr<IConnector> neighborConnector;
        if (FAILED(subConnector->GetConnectedTo(neighborConnector.put())) || !neighborConnector)
            continue;
        wil::com_ptr<IPart> neighborPart;
        if (FAILED(neighborConnector->QueryInterface(IID_PPV_ARGS(neighborPart.put()))))
            continue;
        wil::com_ptr<IDeviceTopology> neighborTopology;
        if (FAILED(neighborPart->GetTopologyObject(neighborTopology.put())))
            continue;
        wil::unique_cotaskmem_string neighborDeviceId;
        if (FAILED(neighborTopology->GetDeviceId(neighborDeviceId.put())))
            continue;
        if (endpointDeviceId && _wcsicmp(neighborDeviceId.get(), endpointDeviceId) == 0)
            continue;
        if (otherDeviceId && _wcsicmp(neighborDeviceId.get(), otherDeviceId) == 0)
            continue;

        if (auto indirect = TryActivateBtAudioControl(enumerator, neighborDeviceId.get(), true))
            return indirect;
    }
    return {};
}

} // namespace

std::wstring GetDeviceName(IPropertyStore& propertyStore) {
    wil::unique_prop_variant propName;
    PropVariantInit(&propName);
    propertyStore.GetValue(PKEY_Device_FriendlyName, &propName);
    LPCWSTR name = propName.vt == VT_LPWSTR && propName.pwszVal ? propName.pwszVal : L"no name";
    return std::wstring(name);
}

GUID GetContainerId(IPropertyStore& propertyStore) {
    wil::unique_prop_variant propContainerId;
    PropVariantInit(&propContainerId);
    propertyStore.GetValue(PKEY_Device_ContainerId, &propContainerId);
    GUID containerId = propContainerId.vt == VT_CLSID && propContainerId.puuid ? *propContainerId.puuid : GUID_NULL;
    return containerId;
}

std::vector<BluetoothConnector> BluetoothAudioDeviceEnumerator::EnumerateAudioDevices() {
    std::unordered_map<GUID, BluetoothConnector, GUIDHasher, GUIDEqualityComparer> bluetoothConnectors;
    std::unordered_map<GUID, std::wstring, GUIDHasher, GUIDEqualityComparer> containers = DeviceContainerEnumerator::EnumerateContainers();

    wil::com_ptr<IMMDeviceEnumerator> pEnumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), pEnumerator.put_void());
    winrt::check_hresult(hr);

    wil::com_ptr <IMMDeviceCollection> pDevices;
    hr = pEnumerator->EnumAudioEndpoints(eRender, DEVICE_STATEMASK_ALL, pDevices.put());
    winrt::check_hresult(hr);

    UINT deviceCount = 0;
    winrt::check_hresult(pDevices->GetCount(&deviceCount));

    for (UINT i = 0; i < deviceCount; ++i) {
        wil::com_ptr<IMMDevice> pDevice;
        if (FAILED(pDevices->Item(i, pDevice.put())))
            continue;

        // No need to get IMMEndpoint because we already know it's a render device
        //winrt::com_ptr<IMMEndpoint> pEndPoint = pDevice.as<IMMEndpoint>();

        wil::unique_cotaskmem_string pDeviceId;
        pDevice->GetId(pDeviceId.put());

        DWORD state = 0;
        if (FAILED(pDevice->GetState(&state)))
            continue;
        LPCWSTR stateStr = L"unknown";
        switch (state) {
        case DEVICE_STATE_ACTIVE:
            stateStr = L"active";
            break;
        case DEVICE_STATE_DISABLED:
            stateStr = L"disabled";
            break;
        case DEVICE_STATE_NOTPRESENT:
            stateStr = L"absent";
            break;
        case DEVICE_STATE_UNPLUGGED:
            stateStr = L"unplugged";
            break;
        }


        wil::com_ptr<IPropertyStore> pPropertyStore;
        if (FAILED(pDevice->OpenPropertyStore(STGM_READ, pPropertyStore.put())))
            continue;
        std::wstring deviceName = GetDeviceName(*pPropertyStore.get());
        GUID containerId = GetContainerId(*pPropertyStore.get());

        DebugLogl(DebugLogStream{} << L"device name: " << deviceName << L", state: " << stateStr << ", id: " << pDeviceId.get() << ", container: " << containerId);

        wil::com_ptr<IDeviceTopology> pTopology;
        if (FAILED(pDevice->Activate(__uuidof(IDeviceTopology), CLSCTX_ALL, NULL, pTopology.put_void())))
            continue;

        UINT connectorCount = 0;
        if (FAILED(pTopology->GetConnectorCount(&connectorCount)))
            continue;
        for (UINT i = 0; i < connectorCount; ++i) {
            wil::com_ptr<IConnector> pConnector;
            if (FAILED(pTopology->GetConnector(i, pConnector.put())))
                continue;

            wil::com_ptr<IConnector> pOtherConnector;
            pConnector->GetConnectedTo(pOtherConnector.put());
            if (pOtherConnector == nullptr)
                continue;

            wil::com_ptr<IPart> pPart{ pOtherConnector.query<IPart>() };
            wil::com_ptr<IDeviceTopology> pOtherTopology;
            if (FAILED(pPart->GetTopologyObject(pOtherTopology.put())))
                continue;
            wil::unique_cotaskmem_string otherDeviceId;
            if (FAILED(pOtherTopology->GetDeviceId(otherDeviceId.put())))
                continue;

            DebugLogl(DebugLogStream{} << L"connected to " << otherDeviceId.get());

            wil::com_ptr<IKsControl> pKsControl = FindBtAudioControlForTopology(
                pEnumerator.get(), pOtherTopology.get(), otherDeviceId.get(), pDeviceId.get());
            if (!pKsControl)
                continue;

            std::unordered_map<GUID, BluetoothConnector, GUIDHasher, GUIDEqualityComparer>::iterator ite = bluetoothConnectors.find(containerId);
            if (ite == bluetoothConnectors.end()) {
                std::unordered_map<GUID, std::wstring, GUIDHasher, GUIDEqualityComparer>::const_iterator containerIte = containers.find(containerId);
                const std::wstring& containerName = containerIte != containers.cend() ? containerIte->second : deviceName;
                ite = bluetoothConnectors.emplace(std::piecewise_construct, std::forward_as_tuple(containerId), std::forward_as_tuple(containerName)).first;
            }

            ite->second.addConnectorControl(pKsControl, state);
        }
    }
    
    std::vector<BluetoothConnector> connectors;
    for (auto ite = bluetoothConnectors.begin(); ite != bluetoothConnectors.end(); ++ite)
        connectors.emplace_back(std::move(ite->second));
    return connectors;
}

void BluetoothConnector::addConnectorControl(const wil::com_ptr<IKsControl>& connectorControl, DWORD state) {
    m_ksControls.emplace_back(connectorControl);
    m_isConnected |= state == DEVICE_STATE_ACTIVE;
}

void BluetoothConnector::GetKsBtAudioProperty(ULONG property) {
    KSPROPERTY ksProperty;
    ksProperty.Set = KSPROPSETID_BtAudio;
    ksProperty.Id = property;
    ksProperty.Flags = KSPROPERTY_TYPE_GET;

    ULONG bytesReturned;
    for (wil::com_ptr<IKsControl> &ksControl : m_ksControls) {
        HRESULT hr = ksControl->KsProperty(&ksProperty, sizeof(ksProperty), NULL, 0, &bytesReturned);
        DebugLogHresult(hr);
    }
}
