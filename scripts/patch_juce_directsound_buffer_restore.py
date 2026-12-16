#!/usr/bin/env python3
"""Bound a pinned JUCE DirectSound output buffer-loss retry.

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


def apply_patch(source: str) -> tuple[str, bool]:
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
