// SPDX-License-Identifier: AGPL-3.0-only
import test from "node:test";
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import {inflateSync} from "node:zlib";
const dims={"gate":[360,480],"drive":[360,480],"amp":[1000,428],"cab":[1000,428],"chassis":[1320,880],"stage":[910,423],"deck":[900,144],"patch":[206,115],"input":[92,18],"output":[92,18],"goldcap":[160,161],"ampcap":[84,84],"rest":[138,138],"pressed":[138,138],"ledon":[42,42],"ledoff":[42,42],"rockeron":[126,164],"rockeroff":[126,164],"navthumb":[354,64]};
test("V6.5 independent embedded PNGs have exact dimensions and nonempty image data",()=>{
 for(const [name,[w,h]] of Object.entries(dims)){
  const b=readFileSync(new URL("../design-references/guitar-fx/assets/gfx-v65-"+name+".png",import.meta.url));
  assert.equal(b.subarray(0,8).toString("hex"),"89504e470d0a1a0a",name);
  assert.equal(b.readUInt32BE(16),w,name);assert.equal(b.readUInt32BE(20),h,name);
  let p=8,dat=[];while(p+12<=b.length){const n=b.readUInt32BE(p),tag=b.toString("ascii",p+4,p+8);assert(p+12+n<=b.length);if(tag==="IDAT")dat.push(b.subarray(p+8,p+8+n));p+=n+12;if(tag==="IEND")break;}
  assert(inflateSync(Buffer.concat(dat)).length>0,name);
 }
});
test("moving hardware has stable projected pointer and fixed independent press bounds",()=>{
 const a=readFileSync(new URL("../engine/builtin_fx/GuitarRigForge65Art.h",import.meta.url),"utf8");
 const editor=readFileSync(new URL("../engine/builtin_fx/GuitarRigEditor.h",import.meta.url),"utf8");
 assert(a.includes("r*(pedal?.98f:1.f)*std::cos(a)"));
 assert(a.includes("centreState(g,art->rest,art->pressed,b.getLocalBounds().toFloat(),down,.68f)"));
 assert(a.includes("g.reduceClipRegion(centre)"));
 assert(editor.includes("centreState(g,forge_.ledoff,forge_.ledon,led(b),accepted_.blocks[m].enabled,.68f)"));
 assert(editor.includes("driveSlider_.onValueChange"));
 assert(editor.includes("processor_.queueProgram(draft_,id,selectedBank_)"));
 for(let i=0;i<=100;i++){const v=i/100,theta=(-135+270*v)*Math.PI/180;assert(Math.hypot(.30*Math.sin(theta),-.045-.30*.98*Math.cos(theta))+.065/2<.5);}
});

test("FORGE idle redraws only when observed quantized meter, status or accepted power changes",()=>{
 const e=readFileSync(new URL("../engine/builtin_fx/GuitarRigEditor.h",import.meta.url),"utf8");
 const tick=e.slice(e.indexOf("void timerCallback() override"),e.indexOf("void loadArt()"));
 assert(tick.includes("if(inputChanged||outputChanged)"));assert(tick.includes("meterIn_.observe(input,fresh,live,meterNow)"));assert(tick.includes("if(live!=meterLive_)"));
 assert(tick.includes("if(!usesHardwareChrome()){repaint();return;}"));
 assert(!tick.trimEnd().endsWith("repaint();\n    }"));
 assert(e.includes("if(!usesHardwareChrome())loadArt();"));
 assert(e.includes("lastSerial_=processor_.observedBlockSerial();"));
 assert(e.includes("hasObservedBlock_&&nowMs_-lastBlockMs_<900"));
 assert(e.includes("repaintParameter(module);"));
});

test("FORGE Windows probe is explicit owner-only exact-head qualification",()=>{
 const w=readFileSync(new URL("../.github/workflows/guitar-fx-native-smoke.yml",import.meta.url),"utf8");
 assert(w.includes("workflow_dispatch:"));assert(!w.includes("pull_request:"));
 assert(w.includes("needs: authorize"));assert(w.includes('[[ "$ACTOR" == "$OWNER" ]]'));
 assert(w.includes('"$EXPECTED_SHA" == "$GITHUB_SHA"'));assert(w.includes("Required CI Merge Gate"));
});

test("signal path focus uses bounded Figma optical layers independently from DSP bypass",()=>{
 const a=readFileSync(new URL("../engine/builtin_fx/GuitarRigForge65Art.h",import.meta.url),"utf8");
 const e=readFileSync(new URL("../engine/builtin_fx/GuitarRigEditor.h",import.meta.url),"utf8");
 assert(!e.includes("0x80654d2d"));
 assert(!a.includes("opticalWell(g,{x+6,y,172,136},intensity,false)"));
 assert(a.includes("opticalWell(g,{x+20,y+138,144,10},intensity,true)"));
 assert(a.includes("x+20,y+143,144,1.5f"));
 assert(e.includes("chainSelection(g,{x,666,184,148},opticalPaint_[i])"));
 assert(e.includes("focusButtons_[i].onStateChange=[this]{updateOpticalTargets();}"));
 assert(e.includes("usesPrecisionChrome()?acceptedEnabled(i):accepted_.blocks[i].enabled")&&e.includes("(enabled?\"ON\":\"OFF\")"));
 const board=readFileSync(new URL("../engine/builtin_fx/GuitarRigDynamicBoard.inl",import.meta.url),"utf8");
 assert(board.includes("blockIndex(accepted_,draft_.blocks[index].id)")&&board.includes("pendingBlock(i)"),"readback follows identity, not position");
});

import "./guitar_fx_forge66_motion.test.mjs";

test("V7 independent Figma PNG atlas has registered physical states and native-only shell",()=>{
 const b=readFileSync(new URL("../design-references/guitar-fx/assets/gfx-v7-shell.png",import.meta.url));
 assert.equal(b.subarray(0,8).toString("hex"),"89504e470d0a1a0a");
 assert.equal(b.readUInt32BE(16),680);assert.equal(b.readUInt32BE(20),860);
 let p=8,dat=[];while(p+12<=b.length){const n=b.readUInt32BE(p),tag=b.toString("ascii",p+4,p+8);assert(p+12+n<=b.length);if(tag==="IDAT")dat.push(b.subarray(p+8,p+8+n));p+=n+12;if(tag==="IEND")break;}
 assert(inflateSync(Buffer.concat(dat)).length>0);
 const e=readFileSync(new URL("../engine/builtin_fx/GuitarRigEditor.h",import.meta.url),"utf8");
 const art=readFileSync(new URL("../engine/builtin_fx/GuitarRigForge65Art.h",import.meta.url),"utf8");
 assert(e.includes("preset_.setVisible(false)")&&e.includes("addChildComponent(presetMenu_)"));
 assert(e.includes("stomp_.setToggleState(accepted_.blocks[0].enabled")&&e.includes("driveStomp_.setToggleState(accepted_.blocks[1].enabled"));
 assert(art.includes("const bool down=pressed||b.getToggleState()"));
 assert(e.includes("accepted_.blocks[i].enabled?shell_.moduleOn:shell_.moduleOff"));
 assert(e.includes("hostClose_")&&e.includes("displayFit(anchor)"));
});

test("V6.8 uses shared caption and one exact FIELD native probe",()=>{
 const e=readFileSync(new URL("../engine/builtin_fx/GuitarRigEditor.h",import.meta.url),"utf8");
 assert(e.includes("armix::ui::MixerCaptionButton close_")&&e.includes("close_.setBounds(scaled({1262,29,24,24}))"));
 assert(!e.includes("shell_.close"));
 const cm=readFileSync(new URL("../CMakeLists.txt",import.meta.url),"utf8");
 assert(cm.includes("ARMIX_FORGE_FIELD_SMOKE=1")&&cm.includes("VerifyForgeField.cmake"));
});

test("V7 uses continuous titanium raster and Bender-derived physical state artwork",()=>{
 const b=readFileSync(new URL("../design-references/guitar-fx/assets/gfx-v7-header.png",import.meta.url));
 assert.equal(b.subarray(0,8).toString("hex"),"89504e470d0a1a0a");
 assert.equal(b.readUInt32BE(16),2592);assert.equal(b.readUInt32BE(20),136);
 let p=8,dat=[];while(p+12<=b.length){const n=b.readUInt32BE(p),tag=b.toString("ascii",p+4,p+8);assert(p+12+n<=b.length);if(tag==="IDAT")dat.push(b.subarray(p+8,p+8+n));p+=n+12;if(tag==="IEND")break;}
 assert(inflateSync(Buffer.concat(dat)).length>0);
 const e=readFileSync(new URL("../engine/builtin_fx/GuitarRigEditor.h",import.meta.url),"utf8");
 const a=readFileSync(new URL("../engine/builtin_fx/GuitarRigForge65Art.h",import.meta.url),"utf8");
 assert(a.includes("BinaryData::gfxv7header_png")&&a.includes("BinaryData::gfxv7shell_png"));
 assert(e.includes("image(g,shell_.header,{12,9,1296,68})")&&e.includes("image(g,shell_.captionBezel,{1258,24,32,34})"));
 assert(!e.includes("rigOn?forge_.rockeron:forge_.rockeroff"));
 assert(e.includes("RowHitLook")&&e.includes("g.fillRect(b.getLocalBounds())"));
});
