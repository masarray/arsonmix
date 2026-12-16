#!/usr/bin/env python3
"""Guard the Windows audio endpoint scan in the pinned JUCE 8.0.15 source.

FIELD 39d0efa WER recorded 0xc0000005 at RVA 0xc4f5f5 while reading
the enumerator vtable in WASAPIAudioIODeviceType::getDefaultEndpoint.
Retain one scan-local COM owner; do not let a nested Windows callback
re-enter enumeration, or publish an empty list on a transient COM failure.
This does not change route admission, DSP, or the audio callback.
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


def apply_patch(source: str) -> tuple[str, bool]:
    if all(source.count(after) == 1 for after in NEW):
        return source, False
    if any(source.count(before) != 1 for before in OLD) or any(after in source for after in NEW):
        raise ValueError("JUCE_WASAPI_SCAN_PATCH_UNSUPPORTED_SOURCE")
    for before, after in zip(OLD, NEW):
        source = source.replace(before, after, 1)
    return source, True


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
