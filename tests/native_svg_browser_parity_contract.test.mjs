import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';
import test from 'node:test';
const read = name => readFileSync(new URL('../'+name, import.meta.url), 'utf8').replace(/\r\n/g, '\n');
const main=read('src/Main.cpp'), host=read('src/browser/WebViewBrowserHost.h'),
  native=read('src/native_mixer/NativeMixerPilotWindow.h'), cmake=read('CMakeLists.txt'),
  field=read('.github/workflows/native-mixer-hardware.yml');
test('Windows SVG FIELD compiles the independent Browser but no WebView mixer',()=>{
  assert.doesNotMatch(cmake,/if\(ARMIX_NATIVE_MIXER_PRIMARY AND ARMIX_BROWSER_WORKSPACE\)\s*message\(FATAL_ERROR/);
  assert.match(field,/-DARMIX_NATIVE_WEBVIEW_FREE=ON -DARMIX_BROWSER_WORKSPACE=ON/);
  assert.match(field,/-NativeSvgField -BrowserRuntimeStaging/);
  assert.match(main,/separateBrowserWorkspaceBuilt",browserHost_!=nullptr&&bool\(nativeMixerHost_->onBrowser\)/);
  assert.match(main,/const bool browserMixerReady=nativeGuiReady_/);
  assert.match(main,/browserHost_\.reset\(\);[^\n]*\n#endif\n        nativeMixerHost_\.reset\(\);/);
});
test('native CEF dock uses JUCE ownership and never enters the WebView peer path',()=>{
  const plan=host.split('const auto dock=dockedBody(g);')[1].split('juce::Component* pane=nullptr;')[0];
  assert.match(plan,/Presentation::nativeMixer[\s\S]*workspace_\.place\(area,g\)[\s\S]*onNativeMixerBody[\s\S]*return/);
  assert.doesNotMatch(plan,/SetWindowPos|evaluateJavascript/);
  assert.match(native,/setResponsiveBounds\(mixerArea/);
  assert.match(native,/audioPanel\.toFront\(false\)/);
  assert.match(native,/menu\.addItem\(14,"YouTube"\)/);
});
