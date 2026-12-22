# BrowserRuntime bridge FIELD: verified reconstruction on Windows

Use only a previously verified, clean BrowserRuntime from a trusted ArSonMix GitHub
build or the extracted verified CEF-only component. Do not use a folder involved
in a quarantine or restore a quarantined file.

Check the new bridge ZIP SHA-256 against its trusted CI receipt. From a trusted
checkout containing this helper, run in Windows PowerShell (no Python required):

```powershell
.\scripts\assemble_browser_runtime_bridge.ps1 -TrustedCefDirectory 'C:\ArSonMix-clean\BrowserRuntime' -BridgeZip 'C:\Downloads\ArSonMix-BrowserBridge.zip' -OutputDirectory 'C:\ArSonMix-new-copy\BrowserRuntime' -ExpectedSource '<CI source commit>' -ExpectedManifestSha256 '<CI runtime manifest SHA-256>'
```

Supply the exact source and manifest digest from the CI receipt, not from the
downloaded ZIP. The parent directory must already exist and BrowserRuntime must
not exist in it. The helper never runs a binary, modifies the old installation,
or copies its broker DLL, filter assets, logs, or profile. It copies only the CEF
files authorized by the new trusted manifest and checks the SHA-256 of every
resulting file. If the OS or your administrator blocks the script or file, do not
change any protection or policy: use an approved full package instead. No
installation, Defender disposition, code signing or release claim follows from a
successful integrity check alone.
