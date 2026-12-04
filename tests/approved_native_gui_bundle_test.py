"""Guard that Windows bundles the literal ONE approved Pages /preview/ GUI."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("approved_native_bundle", ROOT / "scripts/build_approved_native_gui.py")
bundle = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bundle)


class ApprovedNativeGuiBundleTests(unittest.TestCase):
    def test_native_is_exact_assembled_public_pages_plus_nonvisual_native_seam(self):
        with tempfile.TemporaryDirectory(prefix="armix-approved-test-") as tmp:
            out, published = Path(tmp) / "bundle", Path(tmp) / "published"
            source = bundle.build_public_pages(published)
            manifest = bundle.stage(out)
            self.assertEqual(manifest["authoritativePagesRoute"], "/preview/")
            # KeyControl must use exactly the reviewed source, not a second skin.
            master = ROOT / "tools/key-control/web/ArSonMix_KeyControl_V6.html"
            resource = "assets/keycontrol-v61.html"
            self.assertEqual((out / resource).read_bytes(), master.read_bytes())
            self.assertEqual(bundle.sha256(master.read_bytes()), "1355ac38a4f50fe1767c05e7acecb7f7ab77af6dee44be195a7ed42a9a9aea0d")
            self.assertIn({"path": resource, "sha256": "1355ac38a4f50fe1767c05e7acecb7f7ab77af6dee44be195a7ed42a9a9aea0d"}, manifest["files"])
            self.assertIn('"/assets/keycontrol-v61.html"', (out / "ApprovedGuiResources.h").read_text("utf-8"))
            self.assertFalse((source / resource).exists())
            native_key = (out / "assets/keycontrol-native.html").read_bytes()
            self.assertEqual(native_key.replace(b'<script src="keycontrol-native-frame.js"></script>', b'', 1), master.read_bytes())
            for name in ("frame", "host"):
                path = "assets/keycontrol-native-" + name + ".js"
                self.assertEqual((out / path).read_bytes(), (master.parent / ("native-" + name + ".js")).read_bytes())
                self.assertFalse((source / path).exists())
                self.assertIn(path, {f["path"] for f in manifest["files"]})
            self.assertFalse((source / "assets/keycontrol-native.html").exists())
            child = (out / "player-window.html").read_text("utf-8")
            self.assertIn('data-armix-player-window="true"', child)
            self.assertIn("assets/mixer-contextual-buttons.js", child)
            self.assertNotIn("approved-native-bridge.js", child)
            self.assertIn("player-window.html", {f["path"] for f in manifest["files"]})
            self.assertFalse((source / "player-window.html").exists())
            self.assertEqual(manifest["authoritativePagesOutput"], "preview/index.html")
            self.assertEqual(manifest["adapterState"], "SCAFFOLD_ONLY__NOT_LIVE_PCM")
            approved = (source / "index.html").read_text("utf-8")
            native = (out / "index.html").read_text("utf-8")
            self.assertEqual(bundle.public_from_native(native), approved)
            # UX-1 regression: the premium calm icon CSS previously lived in
            # site/preview/mixer.html, which the real Pages/Windows assembler
            # NEVER reads. Assert its actual output bytes and native parity.
            runtime_css = "arsonmix-approved-runtime.css"
            deployed_css = (out / "assets" / runtime_css).read_text("utf-8")
            self.assertEqual(
                deployed_css,
                (source / "assets" / runtime_css).read_text("utf-8"))
            self.assertIn("BEGIN approved owner mixer-section-controls.css", deployed_css)
            self.assertIn(
                'html.armix-native-desktop .status-bar .state[data-telemetry="true"]::before',
                deployed_css)
            self.assertIn(
                'html.armix-native-desktop .status-bar .warning[data-telemetry="true"] .armix-health-stat::before',
                deployed_css)
            for metric in ("cpu", "rt", "ram"):
                self.assertIn('data-metric="' + metric + '"', deployed_css)
            for tone in ("normal", "attention", "critical", "unknown"):
                self.assertIn('data-tone="' + tone + '"', deployed_css)
            self.assertIn("arsonmix-approved-runtime.css", approved)
            self.assertIn("arsonmix-approved-runtime.css", native)

            # Structural parity: route/EXT, fader taper and hardware look are
            # composed once into published Pages, never inserted as native CSS.
            self.assertIn("external-out-field", approved)
            self.assertEqual(approved.count("external-out-field"), native.count("external-out-field"))
            self.assertIn("FADER_TAPER=Object.freeze", approved)
            self.assertEqual(approved.count("FADER_TAPER=Object.freeze"), 1)
            self.assertEqual(native.count("FADER_TAPER=Object.freeze"), 1)
            self.assertNotIn('data-armix-o1="physical-output"', native)
            self.assertNotIn("__ARMIX_NATIVE_M2__", approved)
            self.assertIn("__ARMIX_NATIVE_M2__", native)
            # Never let a missing ASIO driver or delayed native snapshot
            # hide the entire mixer. Readback controls remain separately gated.
            self.assertNotIn('id="native-mixer-startup"', native)
            self.assertNotIn('html:not([data-armix-native-roster]) :is(.console-pane,#trackCount){visibility:hidden}', native)
            # M3 native-only scope is embedded inside the existing Pages IIFE:
            # no visual duplication; it must be stripped in public_from_native.
            self.assertIn("window.__ARMIX_NATIVE_SCOPE__=Object.freeze({", native)
            self.assertNotIn("__ARMIX_NATIVE_SCOPE__", approved)
            self.assertIn("nativeMeterPainted", native)
            self.assertNotIn("nativeMeterPainted", approved)
            self.assertIn("nativeWireBounds", native)
            self.assertNotIn("nativeWireBounds", approved)
            # No new CSS override or second mixer: native HTML differs only
            # through exactly reversible data/events/DOM-write optimizations.
            self.assertIn("make,render,findTrack,displayMeterDbfs", native)
            self.assertIn("installGraph(channels,main,edges)", native)
            self.assertIn("if(window.__JUCE__?.backend)return true;", native)
            # V60 public pointerup emits exactly one final change. The
            # native-only handleField seam owns that event/ACK; a second
            # synthetic callback here would duplicate the release.
            self.assertEqual(native.count("handleField({target:g.input,type:'change',altKey:!!ev.altKey});"),1)
            self.assertIn("window.__ARMIX_NATIVE_M2__?.consumeField?.(event);return;", native)
            self.assertNotIn("consumeField?.({target:g.input,type:'change'})", native)
            self.assertEqual(manifest["approvedPagesHtmlSha256"], bundle.sha256((source / "index.html").read_bytes()))
            self.assertNotEqual(native, (ROOT / "web/index.html").read_text("utf-8"))
            self.assertIn("approved-native-bridge.js", native)
            # Native-only pure Device Setup VM must load BEFORE the approved
            # bridge and must never change the public /preview/ HTML.
            self.assertIn('assets/approved-device-view-model.js', native)
            self.assertNotIn('assets/approved-device-view-model.js', approved)
            self.assertLess(native.index('assets/approved-native-contract.js'),
                            native.index('assets/approved-device-view-model.js'))
            self.assertLess(native.index('assets/approved-device-view-model.js'),
                            native.index('assets/approved-channel-strip-view-model.js'))
            self.assertLess(native.index('assets/approved-channel-strip-view-model.js'),
                            native.index('assets/approved-fx-rack-view-model.js'))
            self.assertLess(native.index('assets/approved-fx-rack-view-model.js'),
                            native.index('assets/approved-wire-view-model.js'))
            self.assertLess(native.index('assets/approved-wire-view-model.js'),
                            native.index('assets/approved-native-bridge.js'))
            self.assertNotIn('assets/approved-channel-strip-view-model.js', approved)
            self.assertNotIn('assets/approved-fx-rack-view-model.js', approved)
            self.assertNotIn('assets/approved-wire-view-model.js', approved)
            self.assertEqual(
                (out / 'assets/approved-channel-strip-view-model.js').read_bytes(),
                (ROOT / 'web/approved-channel-strip-view-model.js').read_bytes())
            self.assertEqual(
                (out / 'assets/approved-fx-rack-view-model.js').read_bytes(),
                (ROOT / 'web/approved-fx-rack-view-model.js').read_bytes())
            self.assertEqual(
                (out / 'assets/approved-wire-view-model.js').read_bytes(),
                (ROOT / 'web/approved-wire-view-model.js').read_bytes())
            vm_source = (ROOT / "web/approved-device-view-model.js").read_bytes()
            self.assertEqual((out / "assets/approved-device-view-model.js").read_bytes(),
                             vm_source)
            self.assertIn("approved-native-context-menu.js", native)
            context_menu = (out / "assets/approved-native-context-menu.js").read_text("utf-8")
            self.assertIn('document.addEventListener("contextmenu"', context_menu)
            self.assertIn("function deleteStrip(track)", context_menu)
            self.assertIn("hooks.requestDeleteStrip?.(track)", context_menu)
            self.assertIn("hooks.canDeleteStrip", context_menu)
            self.assertIn("orbitAction", context_menu)
            self.assertNotIn("clearTitles", context_menu)
            self.assertNotIn('attributeFilter:["title"]', context_menu)
            self.assertNotIn("wireHoverId", approved)
            self.assertNotIn("wireHoverId", native)
            # H1 uses the SAME native-only /preview/ context handler. Never
            # intercept vendor HWNDs or implement a JS-only global shortcut.
            self.assertIn("arMixHotkeyIntent", context_menu)
            self.assertIn("arMixHotkeyRegistry", context_menu)
            self.assertIn("Please press Hotkey", context_menu)
            self.assertIn("hotkey-add", context_menu)
            # Native-only right-click for channel/rack/slot Power is real
            # Non-exclusive native input, not fake demo power or a WebView click.
            self.assertIn("nativeFxHotkeyTarget", context_menu)
            self.assertIn("SET_FX_RACK_BYPASS", context_menu)
            self.assertIn("SET_FX_SLOT_BYPASS", context_menu)
            self.assertIn("Assign Hotkey", context_menu)
            self.assertIn("Change Hotkey", context_menu)
            self.assertIn("Remove Hotkey", context_menu)
            self.assertIn('data-action="slotPower"', context_menu)
            self.assertIn('data-action="fxOn"', context_menu)
            native_host = (ROOT / "src/Main.cpp").read_text("utf-8")
            hotkey_policy = (ROOT / "src/NativeHotkeyCommandPlan.h").read_text("utf-8")
            self.assertIn("HOTKEY_FX_INSTANCE_NOT_ADMITTED", hotkey_policy)
            self.assertIn("NativeHotkeyCommandPlan::planRegistration", native_host)
            self.assertIn("registrationError(supplied,accepted)", hotkey_policy)
            self.assertIn("NativeHotkeyCommandPlan::dispatch", native_host)
            self.assertIn("findFxSlot(row,mapping.insertId)", hotkey_policy)
            self.assertIn("findFxSlot(row,token.toString())", hotkey_policy)
            self.assertIn("if(found>=0)return -1", hotkey_policy)
            self.assertIn("Browse Parameters…", context_menu)
            self.assertIn("Last Touched Hotkey…", context_menu)
            self.assertIn("arMixFxParameterHotkeyInspect", context_menu)
            self.assertIn("arMixFxParameterHotkeyState", context_menu)
            self.assertIn("SET_FX_PARAM_TOGGLE", context_menu)
            self.assertIn("SET_FX_PARAM_UP", context_menu)
            self.assertIn("SET_FX_PARAM_DOWN", context_menu)
            self.assertIn("resolveFxHotkey", native_host)
            self.assertIn("FxParameterPolicy::find", native_host)
            self.assertIn("lastTouchedParameter", native_host)
            self.assertIn("HOTKEY_PARAMETER_ID_OR_INSTANCE_UNAVAILABLE", native_host)
            self.assertIn("HostedAudioProcessorParameter",
                (ROOT / "src/NativeFxParameterHotkey.h").read_text("utf-8"))
            self.assertIn('routingNativeFxInsertBypass', native_host)
            self.assertIn('routingNativeFxRackBypass', native_host)
            self.assertIn("hotkey-register", context_menu)
            self.assertIn("dismissMenu();deleteStrip(track);return;", context_menu)
            self.assertIn('if(e.key==="Delete")', context_menu)
            self.assertIn("Orbit…", context_menu)
            self.assertIn('withEventListener ("arMixHotkeyIntent"', native_host)
            self.assertIn("fireNativeHotkey", native_host)
            self.assertIn("handleApprovedNativeControl(plan.request)", native_host)
            self.assertIn("onAction(plan.request)", native_host)
            hotkey_registry = (ROOT / "src/NativeHotkeyRegistry.h").read_text("utf-8")
            self.assertIn("::GetAsyncKeyState(vk)&0x8000", hotkey_registry)
            self.assertNotIn("::RegisterHotKey(", hotkey_registry)
            self.assertNotIn("::SetWindowsHookEx", hotkey_registry)
            self.assertIn("registry.poll()", native_host)
            self.assertIn("startTimer(10)", native_host)
            self.assertIn("modifiers==m.modifiers", hotkey_registry)
            self.assertIn("PressEdge", hotkey_registry)
            self.assertNotIn("approved-native-context-menu.js", approved)
            self.assertIn("arMixGuiReady", (out / "assets/approved-native-bridge.js").read_text("utf-8"))
            self.assertIn("nativeBridgeAttached:true",
                (out / "assets/approved-native-bridge.js").read_text("utf-8"))
            # Do not reintroduce #511's no-device hide/overlay regression.
            self.assertNotIn('id="armix-native-boot-guard"', native)
            for asset in (source / "assets").iterdir():
                self.assertEqual((out / "assets" / asset.name).read_bytes(), asset.read_bytes(),
                                 "Native /preview/ asset differs: " + asset.name)
            for name in ("mixer-control-keys.css", "mixer-control-keys.js", "mixer-keys-thin-flat-v9-approved-off-shadow-57x30.png"):
                button = (ROOT / "site/preview-buttons/assets" / name).read_bytes()
                self.assertEqual((out / "assets" / name).read_bytes(), button)
            # Stage D uses ONE compiled CSSOM for both Pages and WebView2.
            self.assertEqual(native.count('<link rel="stylesheet"'), 1)
            # Limiter reuses the original meter rules in its native-only style,
            # never as a second global stylesheet or modified approved Pages CSS.
            self.assertFalse((out / "assets" / "limiter-mixer-meter.css").exists())
            limiter = (out / "assets" / "mixer-native-limiter.js").read_text("utf-8")
            self.assertIn('style.textContent=', limiter)
            self.assertIn('#mxNativeLimiter .meter-box', limiter)
            self.assertIn('assets/limiter-InterVariable.woff2', limiter)
            self.assertNotIn("assets/mixer-native-limiter.js", approved)
            self.assertIn('assets/arsonmix-approved-runtime.css?sha=', native)
            self.assertNotIn('href="assets/mixer-control-keys.css', native)
            self.assertNotIn('href="assets/mixer-wire-dots.css', native)
            self.assertNotIn("console-native.html", native)

    def test_manifest_reproducibility_and_byte_map(self):
        with tempfile.TemporaryDirectory(prefix="armix-approved-test-") as tmp:
            a, b = Path(tmp) / "a", Path(tmp) / "b"
            first = bundle.stage(a)
            second = bundle.stage(b)
            self.assertEqual(first, second)
            self.assertEqual(bundle.verify(a), first)
            header = (a / "ApprovedGuiResources.h").read_text("utf-8")
            self.assertIn("BinaryData::index_html", header)
            self.assertIn("BinaryData::mixercontrolkeys_css", header)
            self.assertIn("BinaryData::arsonmixapprovedruntime_css", header)
            self.assertIn("BinaryData::mixercontrolkeys_js", header)
            self.assertIn("BinaryData::approveddeviceviewmodel_js", header)
            self.assertIn('"/assets/mixer-keys-thin-flat-v9-approved-off-shadow-57x30.png"', header)
            for entry in first["files"]:
                self.assertEqual(bundle.sha256((a / entry["path"]).read_bytes()), entry["sha256"])
            (a / "index.html").write_text("WRONG GUI", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "STALE OR WRONG APPROVED GUI BUNDLE"):
                bundle.verify(a)

    def test_keycontrol_rejects_unapproved_visual_and_resource_collision(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            source = folder / "source.html"
            source.write_bytes(b"unapproved design")
            with self.assertRaisesRegex(ValueError, "KeyControl V6.1 visual master SHA256 mismatch"):
                bundle.stage_keycontrol(source, folder)
            self.assertFalse((folder / "keycontrol-v61.html").exists())
            master = ROOT / "tools/key-control/web/ArSonMix_KeyControl_V6.html"
            source.write_bytes(master.read_bytes())
            for name in ("frame", "host"):
                (folder / ("native-" + name + ".js")).write_bytes((master.parent / ("native-" + name + ".js")).read_bytes())
            target = bundle.stage_keycontrol(source, folder)
            self.assertEqual(target.read_bytes(), source.read_bytes())
            with self.assertRaisesRegex(ValueError, "resource collision"):
                bundle.stage_keycontrol(source, folder)

    def test_native_binary_never_routes_to_another_renderer(self):
        cmake = (ROOT / "CMakeLists.txt").read_text("utf-8")
        cpp = (ROOT / "src/Main.cpp").read_text("utf-8")
        self.assertIn("build_approved_native_gui.py", cmake)
        self.assertIn("ARMIX_APPROVED_GUI_DIR", cmake)
        self.assertNotIn("juce_add_binary_data(ARMixAssets SOURCES\n    web/index.html", cmake)
        self.assertNotIn("web/console-native.html web/console-native.css", cmake)
        self.assertIn("resolveApprovedGuiResource (path, data, size, mime)", cpp)
        self.assertNotIn("BinaryData::consolenative_html", cpp)
        self.assertNotIn("BinaryData::index_html", cpp)
        self.assertIn("withResourceProvider (assetFor)", cpp)


if __name__ == "__main__":
    unittest.main()
