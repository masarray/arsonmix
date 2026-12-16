#!/usr/bin/env python3
"""Publish coherent endpoint inventories in the pinned JUCE 8.0.15 source.

FIELD 39d0efa WER recorded 0xc0000005 at RVA 0xc4f5f5 while reading
the enumerator vtable in WASAPIAudioIODeviceType::getDefaultEndpoint.
Retain one scan-local COM owner; do not let a nested Windows callback
re-enter enumeration, or publish an empty list on a transient COM failure.
FIELD fc6a466 dump unwind also identified HeapFree during destruction of
the retired Devices snapshot in the systemDeviceChanged exchange. A failed
scan must not replace the last inventory. Own enumeration and publication as
one transaction; readers copy under a short lock, never held across a COM
call or a device-change listener. This does not change the audio callback.
"""
import argparse
from pathlib import Path

RELATIVE = Path("modules/juce_audio_devices/native/juce_WASAPI_windows.cpp")
OLD = (
    "    bool hasScanned = false;\n    ComSmartPtr<IMMDeviceEnumerator> enumerator;",
    "        if (check (enumerator->GetDefaultAudioEndpoint (forCapture ? eCapture : eRender,\n"
    "                                                        eMultimedia, dev.resetAndGetPointerAddress())))",
    """    Devices scan()
    {
        if (enumerator == nullptr)
        {
            if (! check (enumerator.CoCreateInstance (__uuidof (MMDeviceEnumerator))))
                return {};

            notifyClient = ComSmartPtr (new ChangeNotificationClient (this), IncrementRef::no);
            enumerator->RegisterEndpointNotificationCallback (notifyClient);
        }

        auto defaultRenderer = getDefaultEndpoint (enumerator, false);
        auto defaultCapture  = getDefaultEndpoint (enumerator, true);

        ComSmartPtr<IMMDeviceCollection> deviceCollection;
        UINT32 numDevices = 0;

        if (! (check (enumerator->EnumAudioEndpoints (eAll, DEVICE_STATE_ACTIVE, deviceCollection.resetAndGetPointerAddress()))
                && check (deviceCollection->GetCount (&numDevices))))
            return {};""",
)
NEW = (
    "    bool hasScanned = false;\n    bool scanInProgress = false;\n    ComSmartPtr<IMMDeviceEnumerator> enumerator;",
    "        if (enumerator != nullptr\n"
    "            && check (enumerator->GetDefaultAudioEndpoint (forCapture ? eCapture : eRender,\n"
    "                                                           eMultimedia, dev.resetAndGetPointerAddress()))\n"
    "            && dev != nullptr)",
    """    Devices scan()
    {
        // A COM call can process device-change events before returning.
        if (scanInProgress)
            return devices;

        const ScopedValueSetter<bool> scanScope (scanInProgress, true);
        auto current = enumerator;
        if (current == nullptr)
        {
            if (! check (current.CoCreateInstance (__uuidof (MMDeviceEnumerator))) || current == nullptr)
                return devices;

            auto client = ComSmartPtr (new ChangeNotificationClient (this), IncrementRef::no);
            if (check (current->RegisterEndpointNotificationCallback (client)))
            {
                enumerator = current;
                notifyClient = std::move (client);
            }
        }

        auto defaultRenderer = getDefaultEndpoint (current, false);
        auto defaultCapture  = getDefaultEndpoint (current, true);

        ComSmartPtr<IMMDeviceCollection> deviceCollection;
        UINT32 numDevices = 0;

        if (! (check (current->EnumAudioEndpoints (eAll, DEVICE_STATE_ACTIVE, deviceCollection.resetAndGetPointerAddress()))
                && deviceCollection != nullptr
                && check (deviceCollection->GetCount (&numDevices))))
            return devices;""",
)


TRANSACTION = (
    (
        """        hasScanned = true;
        devices = scan();""",
        '        (void) refreshDevices();',
    ),
    (
        """    StringArray getDeviceNames (bool wantInputNames) const override
    {
        jassert""",
        """    StringArray getDeviceNames (bool wantInputNames) const override
    {
        const ScopedLock lock (inventoryLock);
        jassert""",
    ),
    (
        """    int getDefaultDeviceIndex (bool /*forInput*/) const override
    {
        jassert""",
        """    int getDefaultDeviceIndex (bool /*forInput*/) const override
    {
        const ScopedLock lock (inventoryLock);
        jassert""",
    ),
    (
        """    int getIndexOfDevice (AudioIODevice* device, bool asInput) const override
    {
        jassert""",
        """    int getIndexOfDevice (AudioIODevice* device, bool asInput) const override
    {
        const ScopedLock lock (inventoryLock);
        jassert""",
    ),
    (
        """        jassert (hasScanned); // need to call scanForDevices() before doing this

        std::unique_ptr<WASAPIAudioIODevice> device;

        auto outputIndex = devices.outputDeviceNames.indexOf (outputDeviceName);
        auto inputIndex  = devices.inputDeviceNames .indexOf (inputDeviceName);

        if (outputIndex >= 0 || inputIndex >= 0)
        {
            device.reset (new WASAPIAudioIODevice (outputDeviceName.isNotEmpty() ? outputDeviceName
                                                                                 : inputDeviceName,
                                                   getTypeName(),
                                                   devices.outputDeviceIds[outputIndex],
                                                   devices.inputDeviceIds [inputIndex],
                                                   deviceMode));

            if (! device->initialise())
                device = nullptr;
        }

        return device.release();""",
        """        String outputId, inputId;

        {
            const ScopedLock lock (inventoryLock);
            jassert (hasScanned); // need to call scanForDevices() before doing this
            const auto outputIndex = devices.outputDeviceNames.indexOf (outputDeviceName);
            const auto inputIndex  = devices.inputDeviceNames .indexOf (inputDeviceName);

            if (outputIndex < 0 && inputIndex < 0)
                return nullptr;

            outputId = devices.outputDeviceIds[outputIndex];
            inputId  = devices.inputDeviceIds [inputIndex];
        }

        auto device = std::make_unique<WASAPIAudioIODevice> (outputDeviceName.isNotEmpty() ? outputDeviceName
                                                                                            : inputDeviceName,
                                                            getTypeName(), outputId, inputId, deviceMode);
        return device->initialise() ? device.release() : nullptr;""",
    ),
    (
        """    bool hasScanned = false;
    bool scanInProgress = false;
    ComSmartPtr<IMMDeviceEnumerator> enumerator;""",
        """    mutable CriticalSection inventoryLock;
    bool hasScanned = false;
    bool scanInProgress = false;
    bool scanPending = false;
    ComSmartPtr<IMMDeviceEnumerator> enumerator;""",
    ),
    (
        """    Devices scan()
    {
        // A COM call can process device-change events before returning.
        if (scanInProgress)
            return devices;

        const ScopedValueSetter<bool> scanScope (scanInProgress, true);
        auto current = enumerator;""",
        """    std::optional<Devices> scan()
    {
        auto current = enumerator;""",
    ),
    (
        """            if (! check (current.CoCreateInstance (__uuidof (MMDeviceEnumerator))) || current == nullptr)
                return devices;""",
        """            if (! check (current.CoCreateInstance (__uuidof (MMDeviceEnumerator))) || current == nullptr)
                return std::nullopt;""",
    ),
    (
        """                && check (deviceCollection->GetCount (&numDevices))))
            return devices;""",
        """                && check (deviceCollection->GetCount (&numDevices))))
            return std::nullopt;""",
    ),
    (
        """    void systemDeviceChanged()
    {
        const auto newDevices = scan();

        if (std::exchange (devices, newDevices) != newDevices)
        {
            hasScanned = true;
            callDeviceChangeListeners();
        }
    }""",
        """    bool refreshDevices()
    {
        {
            const ScopedLock lock (inventoryLock);
            if (scanInProgress)
            {
                scanPending = true;
                return false;
            }
            scanInProgress = true;
        }

        // Windows may notify again inside an endpoint call. Record that work
        // once and replay it after the complete transaction, including disposal.
        const ScopeGuard finish { [this]
        {
            bool pending;
            {
                const ScopedLock lock (inventoryLock);
                scanInProgress = false;
                pending = std::exchange (scanPending, false);
            }
            if (pending)
                deviceChangeDetector.triggerAsyncDeviceChangeCallback();
        } };

        auto fresh = scan();
        const ScopedLock lock (inventoryLock);
        hasScanned = true;
        if (! fresh || *fresh == devices)
            return false;

        // Move a verified generation once; never allocate a copy of the old
        // inventory just to compare it and dispose of both temporaries.
        devices = std::move (*fresh);
        return true;
    }

    void systemDeviceChanged()
    {
        if (refreshDevices())
            callDeviceChangeListeners();
    }""",
    ),
)

def apply_patch(source: str) -> tuple[str, bool]:
    if all(source.count(after) == 1 for _, after in TRANSACTION) and source.count(NEW[1]) == 1:
        return source, False

    if not all(source.count(after) == 1 for after in NEW):
        if any(source.count(before) != 1 for before in OLD) or any(after in source for after in NEW):
            raise ValueError("JUCE_WASAPI_SCAN_PATCH_UNSUPPORTED_SOURCE")
        for before, after in zip(OLD, NEW):
            source = source.replace(before, after, 1)

    start = source.index("class WASAPIAudioIODeviceType final")
    end = source.index("struct MMDeviceMasterVolume", start)
    inventory = source[start:end]
    for before, after in TRANSACTION:
        if inventory.count(before) != 1 or after in inventory:
            raise ValueError("JUCE_WASAPI_INVENTORY_PATCH_UNSUPPORTED_SOURCE")
        inventory = inventory.replace(before, after, 1)
    return source[:start] + inventory + source[end:], True


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--juce-root", type=Path, required=True)
    args = parser.parse_args()
    target = args.juce_root / RELATIVE
    try:
        original = target.read_bytes()
        newline = b"\r\n" if b"\r\n" in original else b"\n"
        result, modified = apply_patch(original.decode("utf-8").replace("\r\n", "\n"))
        if modified:
            target.write_bytes(result.encode("utf-8").replace(b"\n", newline))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print("JUCE_WASAPI_ENDPOINT_SCAN=" + ("PATCHED" if modified else "VERIFIED"))

