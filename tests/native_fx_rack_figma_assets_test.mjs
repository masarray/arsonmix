import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createHash} from 'node:crypto';
const dir='design-references/native-svg-mixer/fx-rack/';
const read=f=>readFileSync(f,'utf8');
const hash=b=>createHash('sha256').update(b).digest('hex');
test('FX Rack paints the actual Figma glyphs and the released optical caps',()=>{
 const m=JSON.parse(read(dir+'provenance.json'));
 assert.equal(m.sourceNodes['rack_power_on.svg'],'37:4054');
 assert.equal(m.sourceNodes['rack_power_off.svg'],'236:9939');
 assert.equal(m.sourceNodes['rack_remove.svg'],'37:4062');
 assert.equal(hash(readFileSync(m.materialSource)),m.materialSourceSha256);
 const cmake=read('cmake/NativeMixerArtwork.cmake');
 for(const [name,digest] of Object.entries(m.assets)){
   assert.equal(hash(readFileSync(dir+name)),digest);
   assert.ok(cmake.includes('/fx-rack/'+name));
 }
 const off=read(dir+'rack_power_off.svg'),on=read(dir+'rack_power_on.svg');
 assert.match(off,/#8997A0/);
 assert.match(on,/#38F568/);
 assert.equal(off.match(/ d="([^"]+)"/)[1],on.match(/ d="([^"]+)"/)[1]);
 assert.doesNotMatch(off,/#ee6b69|#e83c48/i);
 const rack=read('src/native_mixer/NativeMixerBank.h');
 assert.match(rack,/face==FxPowerFace::on[\s\S]*?art.litCap:art.idleCap/);
 assert.match(rack,/bounds.getWidth\(\)\/sourceSide/);
 assert.match(rack,/pressed\?art.deletePress:art.deleteCap/);
 assert.match(rack,/pressedRemoveFx==insert.instance/);
});

test('native mixer reuses the approved Figma WIRE and sidebar faces at their original sizes',()=>{
 const dir='design-references/native-svg-mixer/webview-parity/';
 const m=JSON.parse(read(dir+'p1-wire-rail-provenance.json'));
 const cmake=read('cmake/NativeMixerArtwork.cmake');
 const art=read('src/native_mixer/MixerHardwareArtwork.h');
 for(const [name,info] of Object.entries(m.assets)){
   const bytes=readFileSync(dir+name);
   assert.equal(hash(bytes),info.sha256,name);
   const root=bytes.toString('utf8').match(/<svg\b[^>]+>/)[0];
   assert.ok(root.includes('width="'+info.width+'"')&&root.includes('height="'+info.height+'"'),name);
   const retiredPrototype=name==='wire_level.svg'||name==='wire_level_notch.svg';
   // Keep the Figma prototype hashes intact even though the signed-off
   // WebView silhouette replaces only these two prototype layers.
   assert.equal(cmake.includes('/webview-parity/'+name),!retiredPrototype,name);
   assert.equal(art.includes('NativeMixerArtworkBinary::'+name.replace('.svg','_svg')),!retiredPrototype,name);
 }
 const bank=read('src/native_mixer/NativeMixerBank.h');
 assert.match(bank,/const auto out=jack\(true\),in=jack\(false\);[\s\S]*?art\.drawWireFaces\(g,out,in,level,wireInConnected\?accent\(\):/);
 assert.match(bank,/art\.drawSectionGlyph\(g,row==Row::wire/);
});


test('receiver LVL uses the exact WebView mask and draws the original 20px face',()=>{
 const pathData=svg=>svg.match(/<path\b[^>]*\sd="([^"]+)"/)?.[1];
 const css=read('site/preview-v2/assets/mixer-wire-dots.css');
 const start=css.indexOf('.strip .wire-tray .wire-pot.is-idle::before');
 const encoded=css.slice(start).match(/data:image\/svg\+xml;base64,([A-Za-z0-9+/=]+)/)?.[1];
 assert.ok(start>=0&&encoded);
 const cssMask=pathData(Buffer.from(encoded,'base64').toString());
 const sourceMask=pathData(read('site/preview-v2/assets/knob-ICON.svg'));
 const native=read('design-references/native-svg-mixer/webview-parity/wire_level_webview.svg');
 assert.ok(cssMask&&sourceMask&&pathData(native));
 assert.equal(cssMask,sourceMask);
 assert.equal(pathData(native),cssMask);
 assert.match(native,/viewBox="0 0 800 800"/);
 const cmake=read('cmake/NativeMixerArtwork.cmake');
 const art=read('src/native_mixer/MixerHardwareArtwork.h');
 assert.ok(cmake.includes('/webview-parity/wire_level_webview.svg'));
 assert.match(art,/wireLevelMask\(svg\(NativeMixerArtworkBinary::wire_level_webview_svg/);
 assert.match(art,/scaled\(20\.f\/800\.f\)\.rotated\(angle\)/);
});
