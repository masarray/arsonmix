#!/usr/bin/env python3
"""Stabilize pinned JUCE DirectSound output service and per-open identity.

A removed endpoint can return DSERR_BUFFERLOST repeatedly. The JUCE output
service discarded Restore's result and spun forever, starving the worker's
sleep/stop path. Keep the normal output path unchanged; defer persistent loss
to the caller's existing paced retry and thread-exit handling.
"""
import argparse
from pathlib import Path

RELATIVE = Path("modules/juce_audio_devices/native/juce_DirectSound_windows.cpp")
OLD = """        for (;;)
        {
            HRESULT hr = pOutputBuffer->GetCurrentPosition (&playCursor, &writeCursor);

            if (hr == MAKE_HRESULT (1, 0x878, 150)) // DSERR_BUFFERLOST
            {
                pOutputBuffer->Restore();
                continue;
            }

            if (SUCCEEDED (hr))
                break;

            JUCE_DS_LOG_ERROR (hr);
            jassertfalse;
            return true;
        }"""
NEW = """        const auto bufferLost = MAKE_HRESULT (1, 0x878, 150); // DSERR_BUFFERLOST
        auto hr = pOutputBuffer->GetCurrentPosition (&playCursor, &writeCursor);

        if (hr == bufferLost)
        {
            if (FAILED (pOutputBuffer->Restore()))
                return false; // Let run() sleep and check for a stop.

            hr = pOutputBuffer->GetCurrentPosition (&playCursor, &writeCursor);
            if (hr == bufferLost)
                return false;
        }

        if (FAILED (hr))
        {
            JUCE_DS_LOG_ERROR (hr);
            jassertfalse;
            return true;
        }"""


# Keep ownership on the resolved endpoints even if enumeration reorders or
# a duplicate display name gets a new suffix before open(). This deliberately
# does not opt DirectSound into automatic reconnect or change manual defaults.
IDENTITY_EDITS = [
    [
        "                         const int inputDeviceIndex_)\n",
        "                         const int inputDeviceIndex_,\n                         String outputEndpointName_, GUID outputEndpointGuid_,\n                         String inputEndpointName_, GUID inputEndpointGuid_)\n"
    ],
    [
        "          inputDeviceIndex (inputDeviceIndex_)\n",
        "          inputDeviceIndex (inputDeviceIndex_),\n          outputEndpointName (std::move (outputEndpointName_)),\n          inputEndpointName (std::move (inputEndpointName_)),\n          outputEndpointGuid (outputEndpointGuid_),\n          inputEndpointGuid (inputEndpointGuid_)\n"
    ],
    [
        "    int outputDeviceIndex, inputDeviceIndex;\n",
        "    const int outputDeviceIndex, inputDeviceIndex;\n    const String outputEndpointName, inputEndpointName;\n    const GUID outputEndpointGuid, inputEndpointGuid;\n"
    ],
    [
        "    DSoundDeviceList dlh;\n    dlh.scan();\n\n",
        "    // Endpoint identity belongs to the device object, not to a fresh enumeration.\n"
    ],
    [
        "dlh.inputDeviceNames [inputDeviceIndex],\n                                                      dlh.inputGuids [inputDeviceIndex],",
        "inputEndpointName,\n                                                      inputEndpointGuid,"
    ],
    [
        "dlh.outputDeviceNames[outputDeviceIndex],\n                                                        dlh.outputGuids [outputDeviceIndex],",
        "outputEndpointName,\n                                                        outputEndpointGuid,"
    ],
    [
        "        if (DSoundAudioIODevice* const d = dynamic_cast<DSoundAudioIODevice*> (device))\n            return asInput ? d->inputDeviceIndex\n                           : d->outputDeviceIndex;",
        "        if (const auto* d = dynamic_cast<DSoundAudioIODevice*> (device))\n        {\n            if ((asInput ? d->inputDeviceIndex : d->outputDeviceIndex) < 0)\n                return -1;\n\n            return asInput ? deviceList.inputGuids.indexOf (d->inputEndpointGuid)\n                           : deviceList.outputGuids.indexOf (d->outputEndpointGuid);\n        }"
    ],
    [
        "                                            outputIndex, inputIndex);",
        "                                            outputIndex, inputIndex,\n                                            outputIndex >= 0 ? outputDeviceName : String(),\n                                            outputIndex >= 0 ? deviceList.outputGuids [outputIndex] : GUID(),\n                                            inputIndex >= 0 ? inputDeviceName : String(),\n                                            inputIndex >= 0 ? deviceList.inputGuids [inputIndex] : GUID());"
    ],
    [
        "            error = \"Error opening \" + dlh.outputDeviceNames[i] + \": \\\"\" + error + \"\\\"\";",
        "            error = \"Error opening \" + outputEndpointName + \": \\\"\" + error + \"\\\"\";"
    ],
    [
        "                error = \"Error opening \" + dlh.inputDeviceNames[i] + \": \\\"\" + error + \"\\\"\";",
        "                error = \"Error opening \" + inputEndpointName + \": \\\"\" + error + \"\\\"\";"
    ]
]


def apply_patch(source: str) -> tuple[str, bool]:
    source, restore_changed = apply_restore_patch(source)
    if all(source.count(new) == 1 and old not in source for old, new in IDENTITY_EDITS):
        return source, restore_changed
    old_identity_applied = all(source.count(new) == 1 and old not in source
                               for old, new in IDENTITY_EDITS[:-2])
    edits = IDENTITY_EDITS[-2:] if old_identity_applied else IDENTITY_EDITS
    for old, new in edits:
        if source.count(old) != 1 or new in source:
            raise ValueError("JUCE_DIRECTSOUND_IDENTITY_PATCH_UNSUPPORTED_SOURCE")
        source = source.replace(old, new, 1)
    return source, True


def apply_restore_patch(source: str) -> tuple[str, bool]:
    if source.count(NEW) == 1 and OLD not in source:
        return source, False
    if source.count(OLD) != 1 or NEW in source:
        raise ValueError("JUCE_DIRECTSOUND_RESTORE_PATCH_UNSUPPORTED_SOURCE")
    return source.replace(OLD, NEW, 1), True


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--juce-root", type=Path, required=True)
    args = parser.parse_args()
    target = args.juce_root / RELATIVE
    try:
        original = target.read_bytes()
        newline = b"\r\n" if b"\r\n" in original else b"\n"
        updated, changed = apply_patch(original.decode("utf-8").replace("\r\n", "\n"))
        if changed:
            target.write_bytes(updated.encode("utf-8").replace(b"\n", newline))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")
    print("JUCE_DIRECTSOUND_BUFFER_RESTORE=" + ("PATCHED" if changed else "VERIFIED"))
