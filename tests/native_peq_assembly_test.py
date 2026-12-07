#!/usr/bin/env python3
"""Native PEQ vertical-integration invariants in the one approved Pages GUI."""
from pathlib import Path
import sys
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"scripts"))
from compose_native_peq import apply_native_peq
from approved_fx_rack_power import apply_authoritative_fx_power

class NativeParametricEqIntegration(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.original=(ROOT/"site/preview-v2/index.html").read_text("utf-8")
        cls.assembled=apply_native_peq(apply_authoritative_fx_power(cls.original))

    def test_one_authoritative_mixer(self):
        self.assertEqual(self.assembled.count("function sectionFx(t){"),1)
        self.assertEqual(self.assembled.count("function renderFastPicker(){"),1)
        self.assertEqual(self.assembled.count("function insertChosenNativeEq(){"),1)
        self.assertEqual(self.assembled.count('id="fastPicker"'),1)
        self.assertNotIn("preview-v3",self.assembled)
        self.assertEqual(self.assembled.count('src="assets/mixer-native-peq.js?v=eq-graph2-fx-recovery"'),1)
        self.assertEqual(self.assembled.count('src="assets/mixer-native-geq31.js?v=geq-v14h-centered-output"'),1)
        self.assertEqual(self.assembled.count('data-fast-native-geq="1"'),1)
        self.assertEqual(self.assembled.count('function insertChosenNativeGeq(){'),1)
        self.assertEqual(self.assembled.count('src="assets/mixer-native-compressor.js?v=comp-2-fx-recovery"'),1)
        self.assertEqual(self.assembled.count("function insertChosenNativeCompressor(){"),1)
        self.assertEqual(self.assembled.count("function insertChosenNativeThrow(){"),1)
        self.assertEqual(self.assembled.count('src="assets/mixer-native-vocal-throw.js?v=throw-2-fx-recovery"'),1)
        self.assertEqual(self.assembled.count('data-fast-native-throw="1"'),1)
        self.assertEqual(self.assembled.count('data-fast-native-sonku="1"'),1)
        self.assertEqual(self.assembled.count('src="assets/mixer-native-sonku.js?v=sonku-2-fx-recovery"'),1)
        self.assertEqual(self.assembled.count("function insertChosenNativeSonKu(){"),1)

    def test_catalog_driven_guitar_and_one_specialized_sonku_button(self):
        # Main #657: use native catalog for newly compiled FX, not a fifth
        # browser-only Guitar button. Preserve the M4 SonKu specialized editor.
        self.assertIn("const nativeExtra=list.filter(p=>p.format==='Native'",self.assembled)
        self.assertIn("p.id.startsWith('armix.builtin.')",self.assembled)
        self.assertIn("'armix.builtin.8d-sonku.v1'",self.assembled)
        self.assertIn("nativeExtra+eqBuiltin+geqBuiltin+compBuiltin+harmonyBuiltin+throwBuiltin+sonkuBuiltin",self.assembled)
        self.assertIn("const vstItems=list.filter(p=>p.format!=='Native');",self.assembled)
        self.assertIn("(vstItems.length?vstItems.map(p=>",self.assembled)
        self.assertIn('data-fast-id="'+
                      "'+escapeHtml(p.id)+'"+'"',self.assembled)
        self.assertEqual(self.assembled.count('data-fast-native-sonku="1"'),1)
        self.assertNotIn('data-fast-native-guitar',self.assembled)
        self.assertIn("if(b.hasAttribute('data-fast-native-sonku'))",self.assembled)

    def test_native_rack_uses_regular_insert_slot(self):
        self.assertIn("host.insert(activeFxTarget)",self.assembled)
        self.assertNotIn("__ARMIX_NATIVE_M2__",self.assembled)
        self.assertIn("if(t.fx[index]==='Parametric EQ')",self.assembled)
        # Does not fabricate a second EQ rack row or a special before-VST bank.
        self.assertNotIn("builtinEq.slotMarkup",self.assembled)
        self.assertNotIn("PRE VST3",self.assembled)
        self.assertEqual(self.assembled.count('data-fast-native-eq="1"'),1)
        self.assertEqual(self.assembled.count('data-fast-native-comp="1"'),1)
        self.assertIn("if(t.fx[index]==='Compressor')",self.assembled)
        # The assembled preview keeps legacy spellings only as recovery
        # aliases. The one v1 insert advertises Vocal Throw and the shipped
        # desktop bridge dispatches it to the non-browser host.
        self.assertIn("if(t.fx[index]==='Vocal Throw'||t.fx[index]==='Vocal Delay'||t.fx[index]==='ArSon Vocal Throw')",self.assembled)
        self.assertEqual(self.assembled.count('data-fast-native-throw="1"'),1)
        self.assertIn('data-fast-native-throw="1"><span class="fast-effect-title">Vocal Throw</span>',self.assembled)
        self.assertIn("'vocal delay','vocal throw'",self.assembled)
        bridge=(ROOT/"web/approved-fx-rack-view-model.js").read_text("utf-8")
        self.assertNotIn('"armix.builtin.vocal-throw.v1":"ArSonMixNativeVocalThrow"',bridge)

    def test_single_style_owner(self):
        # The approved CSS compiler requires exactly 18 component-owner links.
        # Native EQ styles live within the existing FX rack owner, not a 19th link.
        self.assertNotIn('href="assets/mixer-native-peq.css',self.assembled)
        css=(ROOT/"site/preview-v2/assets/mixer-fx-rack.css").read_text("utf-8")
        self.assertIn(".mx-peq[hidden]{display:none}",css)
        self.assertIn(".mx-sonku[hidden]{display:none!important}",css)
        self.assertIn("#mxNativeSonKu .sk-listener-art",css)
        self.assertNotIn("mixer-native-sonku.css",self.assembled)
        sonku=(ROOT/"site/preview-v2/assets/mixer-native-sonku.js").read_text("utf-8")
        import hashlib
        pins={
            "brushed-graphite.jpg":"a5400c767444b44ee2ce9e5683be59dfc46d14b7",
            "fastener.svg":"97685d0770e94e7db2187d66e5425b4bb4d60b2c",
            "PAN-SLIDER.png":"f9f9699de7fb312b282553d138701017546775bf",
            "room-3d.png":"9407b19ace271883e87b8746ce2a3aa6d8a3cd76",
            "listener-preview.png":"039becc58b034553bbfac22a942cc928f309523a",
            "speaker-approved.png":"9311055a21e2fc48cb4dcc734e569337842661e6",
            "knob.png":"7bae3ba396c9c952d7e549e7236bf4ece257d147",
        }
        for name,expected in pins.items():
            data=(ROOT/"site/preview-v2/assets"/("sonku-v12-"+name)).read_bytes()
            self.assertEqual(hashlib.sha1(f"blob {len(data)}\0".encode("ascii")+data).hexdigest(),expected,name)
        self.assertIn('src="assets/sonku-v12-listener-preview.png"',sonku)
        self.assertIn('data-orientation="front-up-rear"',sonku)
        self.assertIn('src="assets/sonku-v12-room-3d.png"',sonku)
        self.assertEqual(sonku.count('src="assets/sonku-v12-speaker-approved.png"'),2)
        self.assertNotIn('id="skOrbitRail"',sonku)
        self.assertIn('const speakerNodes=',sonku)
        self.assertIn('function projectPair(',sonku)
        bridge=(ROOT/"web/approved-native-bridge.js").read_text("utf-8")
        # Native inline clip owns positioning, never the V12 face dimensions.
        self.assertNotIn("#mxNativeSonKu{width:790px",bridge)
        self.assertNotIn("#mxNativeSonKu .sk-dial{width:",bridge)
        self.assertNotIn("#mxNativeSonKu .sk-content{grid-template-columns:",bridge)
        self.assertIn('arMixBuiltinSonKuAck',sonku)
        self.assertIn('nativeSonKuSet',sonku)
        self.assertNotIn("new AudioContext",sonku)
        self.assertIn("grid-template-columns:minmax(0,1fr) 143px",css)
        script=(ROOT/"site/preview-v2/assets/mixer-native-peq.js").read_text("utf-8")
        self.assertIn('const LOG=Math.log(1000)',script)
        self.assertIn('document.createElementNS(NS,"svg")',script)
        self.assertIn('arMixBuiltinEqAck',script)
        self.assertNotIn("new AudioContext",script)
        compressor=(ROOT/"site/preview-v2/assets/mixer-native-compressor.js").read_text("utf-8")
        self.assertIn('arMixBuiltinCompAck',compressor)
        self.assertIn('arMixBuiltinCompSnapshot',compressor)
        self.assertIn('addedLatencySamples!==0',compressor)
        self.assertNotIn("new AudioContext",compressor)
        self.assertIn(".mx-comp[hidden]{display:none}",css)
        throw=(ROOT/"site/preview-v2/assets/mixer-native-vocal-throw.js").read_text("utf-8")
        self.assertIn("arMixBuiltinThrowAck",throw)
        self.assertIn("arMixBuiltinThrowSnapshot",throw)
        self.assertIn("nativeThrowTrigger",throw)
        self.assertIn('id="vtPreset"',throw)
        self.assertIn("armix-floating-close",throw)
        self.assertNotIn("new AudioContext",throw)

    def test_sonku_native_space_v2_owned_by_single_pcm_graph(self):
        main=(ROOT/"src/Main.cpp").read_text("utf-8")
        processor=(ROOT/"engine/builtin_fx/SonKuSpatialProcessor.h").read_text("utf-8")
        core=(ROOT/"engine/builtin_fx/sonku/SonKuSpatialCore.h").read_text("utf-8")
        js=(ROOT/"site/preview-v2/assets/mixer-native-sonku.js").read_text("utf-8")
        bridge=(ROOT/"src/SonKuNativeBridgeContract.h").read_text("utf-8")
        snapshot=main.split("void emitNativeSonKuSnapshot(",1)[1].split(
            "void servicePendingNativeSonKu()",1)[0]
        for field in ("spacePreset","sourceDistanceMeters","roomAmount","ambience"):
            self.assertIn('values->setProperty("'+field+'"',bridge)
            if field=="spacePreset":
                self.assertIn('values.getProperty("spacePreset"',bridge)
            else:
                self.assertIn('number(values,"'+field+'"',bridge)
            self.assertIn(field,js)
            self.assertIn(field,core)
        self.assertIn("sonku_bridge::schemaVersion()",snapshot)
        self.assertIn("sonku_bridge::acceptedSettings(",snapshot)
        self.assertIn("sonku_bridge::decodeSettings(",main)
        self.assertIn("queueSettings(settings,numeric)",main)
        self.assertIn("complete_.push(",processor)
        self.assertIn("out.writeInt(2)",processor)
        self.assertIn("version==1&&size!=30",processor)
        self.assertIn("version==2&&size!=46",processor)
        self.assertNotIn("new AudioContext",js)
        self.assertIn("[data-sk-room]",js)
        self.assertIn('arMixBuiltinSonKuAck',js)

    def test_sonku_p73_xyz_is_authoritatively_capability_gated(self):
        main=(ROOT/"src/Main.cpp").read_text("utf-8")
        js=(ROOT/"site/preview-v2/assets/mixer-native-sonku.js").read_text("utf-8")
        css=(ROOT/"site/preview-v2/assets/mixer-fx-rack.css").read_text("utf-8")
        bridge=(ROOT/"src/SonKuNativeBridgeContract.h").read_text("utf-8")
        self.assertIn("ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT",bridge)
        self.assertIn('values->setProperty("directElevationDegrees"',bridge)
        self.assertIn('number(values,"directElevationDegrees"',bridge)
        self.assertIn('values.getProperty("directElevationDegrees",{}).isVoid()',bridge)
        self.assertIn('r.schemaVersion===3',js)
        self.assertIn('xyzCapable=measured',js)
        self.assertIn('if(!pending.ack||appliedRequestId!==pending.requestId||',js)
        self.assertIn('acceptSettingsReadback(incoming,r.appliedRequestId,c)',js)
        self.assertIn('id="skElevationRow" for="skElevation" hidden',js)
        self.assertIn('skElevationRow',js)
        self.assertIn(':is(.sk-space-slider,.sk-upgrade)[hidden]{display:none!important}',css)
        self.assertNotIn("new AudioContext",js)
        self.assertIn('sonku_bridge::decodeSettings(',main)

    def test_native_tempo_readback_belongs_to_vocal_throw_not_eq(self):
        # The real C++ dispatcher must populate the exact VocalThrow
        # snapshot, not an unrelated EQ response. Browser-only mocks cannot
        # catch a payload sent on the wrong native event.
        main=(ROOT/"src/Main.cpp").read_text("utf-8")
        def body(start,finish):
            self.assertEqual(main.count(start),1)
            return main.split(start,1)[1].split(finish,1)[0]
        eq=body("void emitNativeEqSnapshot(",
                "void servicePendingNativeEq()")
        vocal=body("void emitNativeThrowSnapshot(",
                   "void servicePendingNativeThrow()")
        fields=("musicSourceChannelId","musicSourceActive",
                "musicLocked","musicBpm","musicConfidence",
                "musicGridAvailable","musicPhaseConfidence",
                "musicBeatAnchorFrame","musicDroppedFrames")
        for field in fields:
            self.assertIn('reply->setProperty("'+field+'"',vocal,
                          "missing accepted Vocal Delay BPM field: "+field)
            self.assertNotIn('reply->setProperty("'+field+'"',eq,
                             "cross-FX snapshot pollution: "+field)
        # After device restart or graph change the last control snapshot
        # is stale. No stale source/phase can be advertised as locked.
        self.assertIn("const bool currentMusicGraph=lastMusicTempo_.active",vocal)
        self.assertIn("lastMusicTempo_.epoch",vocal)
        self.assertIn("lastMusicTempo_.revision",vocal)
        self.assertIn("currentMusicGraph&&",vocal)
        self.assertIn("musicBpm",vocal)
        self.assertIn('juce::String("0")',vocal)
        self.assertIn('"arMixBuiltinThrowSnapshot"',vocal)
        self.assertNotIn('"arMixBuiltinThrowSnapshot"',eq)
        throw_js=(ROOT/"site/preview-v2/assets/mixer-native-vocal-throw.js").read_text("utf-8")
        for field in ("musicLocked","musicBpm","musicGridAvailable",
                      "musicSourceChannelId"):
            self.assertIn(field,throw_js)
        self.assertNotIn("new AudioContext",throw_js)

    def test_builtin_fx_recovery_tracks_clicked_instance_not_latest_window(self):
        names = ("mixer-native-geq31.js", "mixer-native-peq.js",
                 "mixer-native-compressor.js", "mixer-native-harmony.js",
                 "mixer-native-vocal-throw.js", "mixer-native-sonku.js")
        for name in names:
            with self.subTest(fx=name):
                js=(ROOT/"site/preview-v2/assets"/name).read_text("utf-8")
                self.assertIn("dataset.fxTrackId=String(track.id)",js)
                self.assertIn("dataset.fxSlot=String(slot)",js)
        workspace=(ROOT/"site/preview-v2/assets/mixer-contextual-buttons.js").read_text("utf-8")
        self.assertIn("matched=trackId",workspace)
        self.assertIn("item.el.dataset.fxTrackId",workspace)
        self.assertIn("item.el.dataset.fxSlot",workspace)

    def test_fail_closed_on_repeat(self):
        with self.assertRaises(ValueError):
            apply_native_peq(self.assembled)
        with self.assertRaises(ValueError):
            apply_native_peq(self.original.replace("function renderFastPicker(){",
                "function renderFastPickerRenamed(){"))

if __name__=="__main__":
    unittest.main()
