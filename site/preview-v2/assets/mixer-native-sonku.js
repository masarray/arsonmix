/* 8D-SonKu. Presentation only: native JUCE remains the ONLY PCM authority.
   No WebAudio, source simulation, optimistic DSP success or second /preview/. */
(() => {
"use strict";
const ID="armix.builtin.8d-sonku.v1";
const defaults=()=>({startAzimuthDegrees:0,revolutionSeconds:12,
 stereoSpreadDegrees:60,spatialMix:1,outputTrim:.75,moving:true,clockwise:true,
 spacePreset:0,sourceDistanceMeters:1.6,roomAmount:.55,ambience:.30});
const normalizeSettings=s=>({...defaults(),...s});
// Native schema v3 is the ONLY authority that enables elevation controls.
// Public v2 never receives, edits or serializes a speculative XYZ field.
const roomHeights=[3.2,3.2,4.8,7.2];
const elevationLimits=s=>{
 const distance=s.sourceDistanceMeters;
 const height=roomHeights[s.spacePreset];
 if(!Number.isFinite(distance)||!height)return {min:0,max:0};
 const spectralOffset=(s.renderMode===7||s.renderMode===8||s.renderMode===9)?(s.hrtfElevationTrimDegrees??0):0;
  const bottom=Math.max(-40-spectralOffset,Math.asin(Math.max(-1,Math.min(1,(.5-1.45)/distance)))*180/Math.PI);
 const top=Math.min(60-spectralOffset,Math.asin(Math.max(-1,Math.min(1,(height-.5-1.45)/distance)))*180/Math.PI);
 // Keep a 0.1 degree safety margin for C++ float boundary rounding.
 return {min:Math.ceil((bottom+0.001)*10)/10,
         max:Math.floor((top-0.001)*10)/10};
};
const fitElevation=s=>{
 if(!Object.prototype.hasOwnProperty.call(s,"directElevationDegrees"))return s;
 const {min,max}=elevationLimits(s);
 return {...s,directElevationDegrees:Math.min(max,Math.max(min,s.directElevationDegrees))};
};
// Legacy v1/v2 states already persist a LINEAR outputTrim number (0..1).
// Keep the native JSON key and its meaning intact; the visible GAIN dial
// now expresses the SAME linear multiplier in dB and can exceed unity.
// No schema/serialized-bytes migration is necessary.
const toDb=g=>g>0?Math.max(-24,20*Math.log10(g)):-24;
const fromDb=db=>Number(Math.pow(10,Number(db)/20).toFixed(6));
const dbLabel=db=>(db>0?"+":"")+db.toFixed(1)+" dB";
const roomMaxDistance=[10,3.1,6.7,10];
// Factory presets are explicit native scene values, never browser audio DSP.
// A preset applies the COMPLETE documented scene in one ACK-verified command.
// Preserve custom .smix settings until the operator actually selects a preset.
// Curated against operator's *own* immersive reference (3.1 m, MAX early,
// 62% late, 82° spread, +7dB). Scene values are deliberate starting points,
// not acoustic measurements. No background mutation of existing .smix.
const factoryPresets=Object.freeze({
 // 2026-11-16 operator-accepted full scene (source of truth in P9.9
 // native DefaultOrbitStage). Only opt-in P9.9 exposes this preset;
 // existing sessions remain manual until their operator selects it.
 orbitStage:Object.freeze({moving:true,clockwise:true,startAzimuthDegrees:0,
  revolutionSeconds:12,stereoSpreadDegrees:127,spatialMix:1,outputTrim:1.8,
  spacePreset:3,sourceDistanceMeters:2.7,roomAmount:1,ambience:.77,sceneVoicing:1}),
 music:Object.freeze({moving:true,clockwise:true,startAzimuthDegrees:0,
  revolutionSeconds:6.5,stereoSpreadDegrees:82,spatialMix:1,outputTrim:1.9,
  spacePreset:3,sourceDistanceMeters:3.1,roomAmount:1,ambience:.62,sceneVoicing:1}),
 studio:Object.freeze({moving:false,clockwise:true,startAzimuthDegrees:0,
  revolutionSeconds:12,stereoSpreadDegrees:76,spatialMix:1,outputTrim:1.65,
  spacePreset:3,sourceDistanceMeters:4.8,roomAmount:.94,ambience:.72,sceneVoicing:2}),
 wide:Object.freeze({moving:false,clockwise:true,startAzimuthDegrees:0,
  revolutionSeconds:12,stereoSpreadDegrees:98,spatialMix:1,outputTrim:1.7,
  spacePreset:3,sourceDistanceMeters:7.5,roomAmount:1,ambience:.84,sceneVoicing:3}),
 deep:Object.freeze({moving:false,clockwise:true,startAzimuthDegrees:0,
  revolutionSeconds:12,stereoSpreadDegrees:106,spatialMix:1,outputTrim:1.8,
  spacePreset:3,sourceDistanceMeters:10,roomAmount:1,ambience:1,sceneVoicing:0}),
 orbit:Object.freeze({moving:true,clockwise:true,startAzimuthDegrees:0,
  revolutionSeconds:8.5,stereoSpreadDegrees:82,spatialMix:1,outputTrim:1.75,
  spacePreset:3,sourceDistanceMeters:6.5,roomAmount:1,ambience:.83,sceneVoicing:0})
});
const matchFactoryPreset=(s,p99Enabled=false)=>Object.entries(factoryPresets).find(([id,p])=>
  // Older v11/P9.8 binaries cannot misrepresent the P9.9-only preset.
  (id!=="orbitStage" || (p99Enabled && s.sceneVoicing===1)) &&
  s.renderMode===9 && Object.keys(p).every(k=>
   (k==="sceneVoicing" && s[k]===undefined) ||
   Math.abs(Number(s[k])-Number(p[k]))<.00002))?.[0]||"CUSTOM";
const valid=s=>s && Number.isFinite(s.startAzimuthDegrees) &&
 Math.abs(s.startAzimuthDegrees)<=360 &&
 Number.isFinite(s.revolutionSeconds)&&s.revolutionSeconds>=.5&&s.revolutionSeconds<=120 &&
 Number.isFinite(s.stereoSpreadDegrees)&&s.stereoSpreadDegrees>=0&&s.stereoSpreadDegrees<=180 &&
 Number.isFinite(s.spatialMix)&&s.spatialMix>=0&&s.spatialMix<=1 &&
 Number.isFinite(s.outputTrim)&&s.outputTrim>=0&&s.outputTrim<=4 &&
 typeof s.moving==="boolean"&&typeof s.clockwise==="boolean" &&
 Number.isInteger(s.spacePreset) && s.spacePreset>=0 && s.spacePreset<=3 &&
 Number.isFinite(s.sourceDistanceMeters) && s.sourceDistanceMeters>=1.6 &&
 s.sourceDistanceMeters<=roomMaxDistance[s.spacePreset]+.0001 &&
 Number.isFinite(s.roomAmount) && s.roomAmount>=0 && s.roomAmount<=1 &&
 Number.isFinite(s.ambience) && s.ambience>=0 && s.ambience<=1 &&
 (s.sceneVoicing===undefined ||
  (Number.isInteger(s.sceneVoicing) && s.sceneVoicing>=0 && s.sceneVoicing<=3)) &&
 (s.directElevationDegrees===undefined || (
   Number.isFinite(s.directElevationDegrees) &&
   s.directElevationDegrees>= -40 && s.directElevationDegrees<=60 &&
   s.sourceDistanceMeters*Math.cos(s.directElevationDegrees*Math.PI/180)>=.7 &&
   1.45+s.sourceDistanceMeters*Math.sin(s.directElevationDegrees*Math.PI/180)>=.5 &&
   1.45+s.sourceDistanceMeters*Math.sin(s.directElevationDegrees*Math.PI/180)<=
       roomHeights[s.spacePreset]-.5)) &&
 (s.renderMode===undefined || (
    Number.isInteger(s.renderMode)&&s.renderMode>=0&&s.renderMode<=9 &&
    typeof s.musicCompatibleLowFrequency==="boolean" &&
    (s.hrtfElevationTrimDegrees===undefined || (
      Number.isFinite(s.hrtfElevationTrimDegrees) &&
      s.hrtfElevationTrimDegrees>=-30 && s.hrtfElevationTrimDegrees<=20 &&
      ((s.renderMode!==7&&s.renderMode!==8&&s.renderMode!==9) || (s.directElevationDegrees+s.hrtfElevationTrimDegrees>=-40 &&
                            s.directElevationDegrees+s.hrtfElevationTrimDegrees<=60)))) &&
    Number.isFinite(s.headYawDegrees)&&Math.abs(s.headYawDegrees)<=360 &&
    (s.renderMode!==2 || (s.stereoSpreadDegrees>=20&&s.stereoSpreadDegrees<=120))));
const backend=()=>window.__JUCE__?.backend;
const native=()=>typeof backend()?.emitEvent==="function";
const snapshot=()=>window.__ARMIX_NATIVE_M2__?.fxEditorState?.()||
 window.__ARMIX_NATIVE_M2__?.state?.()?.current;
const angle=(v)=>((v%360)+360)%360;
// Owner-approved V12 camera projection; native acoustic angles are unchanged.
const sceneGeometry=Object.freeze({w:560,h:315,cx:280,cy:171,rx:188,ry:64,perspective:.22,sw:42,sh:64.64});
function projectPair(phase,spread,yaw,pair=[{i:0},{i:1}]){
 const g=sceneGeometry;
 for(let i=0;i<2;i++){
  const p=pair[i],deg=angle(phase-yaw+(i?1:-1)*spread/2),a=deg*Math.PI/180;
  const depth=Math.cos(a),scale=1/(1+g.perspective*depth);
  p.deg=deg;p.depth=depth;p.scale=scale;
  p.x=g.cx+g.rx*Math.sin(a)*scale;p.y=g.cy-g.ry*depth*scale;
 }
 // Adaptive tangent spacing only for nearly equal camera depths. The actual
 // orbit/azimuth never changes. Ensure the two sprites do not overlap at a
 // depth-order crossover, including 0-degree spread. Blend out continuously
 // as the depth difference increases, preserving natural perspective overlap.
 const dx=pair[1].x-pair[0].x,dy=pair[1].y-pair[0].y,dist=Math.hypot(dx,dy);
 const a=(phase-yaw)*Math.PI/180,d=Math.cos(a),k=1/(1+g.perspective*d);
 const tx=g.rx*(d+g.perspective)*k*k,ty=g.ry*Math.sin(a)*k*k,n=Math.hypot(tx,ty)||1;
 const ux=dist>1e-8?dx/dist:tx/n,uy=dist>1e-8?dy/dist:ty/n;
 const halfScale=(pair[0].scale+pair[1].scale)/2;
 const gap=Math.min((g.sw*halfScale+4)/Math.max(Math.abs(ux),1e-8),(g.sh*halfScale+4)/Math.max(Math.abs(uy),1e-8));
 const t=Math.min(1,Math.max(0,(Math.abs(pair[0].depth-pair[1].depth)-.035)/.115));
 const minDist=12+(Math.max(12,gap)-12)*(1-t*t*(3-2*t));
 if(dist<minDist){const offset=(minDist-dist)/2;
  pair[0].x-=ux*offset;pair[0].y-=uy*offset;pair[1].x+=ux*offset;pair[1].y+=uy*offset;
 }
 // Back-to-front camera depth. Tie-break by immutable channel identity.
 const first=pair[0].depth>=pair[1].depth?pair[0]:pair[1];
 const second=pair[1-first.i];
 first.z=first.depth>=0?1:4;
 second.z=second.depth>=0?2:first.depth>=0?4:5;
 return pair;
}

const root=document.createElement("section");
root.id="mxNativeSonKu";root.className="mx-sonku";root.hidden=true;
root.setAttribute("role","dialog");root.setAttribute("aria-modal","false");
root.setAttribute("aria-label","8D-SonKu binaural spatial audio");
root.dataset.size="large";
root.innerHTML=`<div class="skv12-panel"><header class="skv12-titlebar sk-head"><span class="skv12-brand">ArSonMix</span><span class="skv12-bar"></span><span class="skv12-name">8D<b>·</b>SonKu</span><span class="skv12-preset-wrap"><select id="skPreset" class="skv12-preset sk-preset" aria-label="SonKu ready-to-use sound presets" aria-description="Ready-to-use spatial scenes; settings remain editable"><option value="CUSTOM">CUSTOM · MANUAL</option><option value="orbitStage">ORBIT STAGE · DEFAULT</option><option value="music">SIGNATURE · IMMERSIVE</option><option value="studio">LARGE STUDIO · LIVE</option><option value="wide">CINEMA · GRAND STAGE</option><option value="deep">VENUE · MEGA SPACE</option><option value="orbit">LIVE ORBIT · SOUND SYSTEM</option></select></span><span id="skChannel" class="skv12-channel">CHANNEL · FX</span><div class="skv12-size-switch" id="sizeSwitch" role="group" aria-label="Editor size"><button type="button" class="skv12-key" data-size="small" data-size-mode="small" aria-label="Small, 80 percent" aria-pressed="false"><i class="skv12-led" aria-hidden="true"></i>SMALL</button><button type="button" class="skv12-key" data-size="large" data-size-mode="large" aria-label="Large, 100 percent" aria-pressed="true"><i class="skv12-led" aria-hidden="true"></i>LARGE</button></div><span class="armix-fx-caption-pair"><button type="button" id="skPower" class="armix-builtin-fx-power" data-fx-state="unknown" aria-label="SonKu FX state unavailable" aria-pressed="false" disabled>⏻</button><button type="button" id="skClose" class="sk-close armix-builtin-fx-close armix-floating-close" aria-label="Close 8D-SonKu">×</button></span></header>
<div class="skv12-face"><i class="skv12-screw skv12-s1"></i><i class="skv12-screw skv12-s2"></i><i class="skv12-screw skv12-s3"></i><i class="skv12-screw skv12-s4"></i><div class="skv12-layout sk-content"><div class="skv12-left sk-stage"><div class="skv12-instrument-label"><span>BINAURAL SPATIAL FIELD</span><span class="skv12-tag"><span id="skAzimuth" class="skv12-azimuth">AZ 000°</span><i class="skv12-lamp"></i><span id="skScreenState">ORBIT ACTIVE</span></span></div><div class="skv12-glass sk-lcd"><div id="skMap" class="skv12-scene" role="group" aria-label="3D spatial room with movable left and right sources">
<img class="skv12-room-art" src="assets/sonku-v12-room-3d.png" alt="" draggable="false">
<img id="skListenerArt" class="skv12-listener-art sk-listener-art" data-orientation="front-up-rear" src="assets/sonku-v12-listener-preview.png" alt="" draggable="false">
<div id="skSourceL" class="skv12-speaker sk-src" data-index="0" tabindex="0" role="slider" aria-label="Left speaker azimuth" aria-valuemin="-180" aria-valuemax="180"><img src="assets/sonku-v12-speaker-approved.png" draggable="false" alt=""></div>
<div id="skSourceR" class="skv12-speaker sk-src" data-index="1" tabindex="0" role="slider" aria-label="Right speaker azimuth" aria-valuemin="-180" aria-valuemax="180"><img src="assets/sonku-v12-speaker-approved.png" draggable="false" alt=""></div>
</div></div><span class="sk-stage-caption sk-sr"></span><div class="skv12-deck sk-rotary-grid"><label class="skv12-rotary sk-rotary"><span class="skv12-caption sk-param-name">REVOLUTION</span><span class="skv12-knob sk-dial"><span class="skv12-well"></span><span class="skv12-knob-body"><span class="skv12-cap sk-dial-cap"><img draggable="false" alt="" src="assets/sonku-v12-knob.png"></span></span><svg viewBox="0 0 100 100" aria-hidden="true"><g class="skv12-arc sk-dial-track"><line class="skv12-led-segment" x1="21.291" y1="82.103" x2="17.897" y2="78.709"/><line class="skv12-led-segment" x1="14.59" y1="74.514" x2="12.082" y2="70.421"/><line class="skv12-led-segment" x1="9.846" y1="65.57" x2="8.363" y2="61.005"/><line class="skv12-led-segment" x1="7.321" y1="55.766" x2="6.944" y2="50.981"/><line class="skv12-led-segment" x1="7.154" y1="45.644" x2="7.905" y2="40.903"/><line class="skv12-led-segment" x1="9.355" y1="35.762" x2="11.192" y2="31.327"/><line class="skv12-led-segment" x1="13.802" y1="26.667" x2="16.623" y2="22.784"/><line class="skv12-led-segment" x1="20.249" y1="18.861" x2="23.899" y2="15.744"/><line class="skv12-led-segment" x1="28.34" y1="12.776" x2="32.617" y2="10.597"/><line class="skv12-led-segment" x1="37.628" y1="8.748" x2="42.296" y2="7.628"/><line class="skv12-led-segment" x1="47.6" y1="7" x2="52.4" y2="7"/><line class="skv12-led-segment" x1="57.704" y1="7.628" x2="62.372" y2="8.748"/><line class="skv12-led-segment" x1="67.383" y1="10.597" x2="71.66" y2="12.776"/><line class="skv12-led-segment" x1="76.101" y1="15.744" x2="79.751" y2="18.861"/><line class="skv12-led-segment" x1="83.377" y1="22.784" x2="86.198" y2="26.667"/><line class="skv12-led-segment" x1="88.808" y1="31.327" x2="90.645" y2="35.762"/><line class="skv12-led-segment" x1="92.095" y1="40.903" x2="92.846" y2="45.644"/><line class="skv12-led-segment" x1="93.056" y1="50.981" x2="92.679" y2="55.766"/><line class="skv12-led-segment" x1="91.637" y1="61.005" x2="90.154" y2="65.57"/><line class="skv12-led-segment" x1="87.918" y1="70.421" x2="85.41" y2="74.514"/><line class="skv12-led-segment" x1="82.103" y1="78.709" x2="78.709" y2="82.103"/></g></svg><span class="skv12-pointer sk-dial-needle"></span><input id="skSpeed" type="range" min="0.5" max="30" step="0.1" value="12" aria-description="Drag up/down, arrow keys or double-click to reset"/></span><output class="skv12-value" id="skSpeedValue"></output></label><label class="skv12-rotary sk-rotary"><span class="skv12-caption sk-param-name">SPEAKER ANGLE</span><span class="skv12-knob sk-dial"><span class="skv12-well"></span><span class="skv12-knob-body"><span class="skv12-cap sk-dial-cap"><img draggable="false" alt="" src="assets/sonku-v12-knob.png"></span></span><svg viewBox="0 0 100 100" aria-hidden="true"><g class="skv12-arc sk-dial-track"><line class="skv12-led-segment" x1="21.291" y1="82.103" x2="17.897" y2="78.709"/><line class="skv12-led-segment" x1="14.59" y1="74.514" x2="12.082" y2="70.421"/><line class="skv12-led-segment" x1="9.846" y1="65.57" x2="8.363" y2="61.005"/><line class="skv12-led-segment" x1="7.321" y1="55.766" x2="6.944" y2="50.981"/><line class="skv12-led-segment" x1="7.154" y1="45.644" x2="7.905" y2="40.903"/><line class="skv12-led-segment" x1="9.355" y1="35.762" x2="11.192" y2="31.327"/><line class="skv12-led-segment" x1="13.802" y1="26.667" x2="16.623" y2="22.784"/><line class="skv12-led-segment" x1="20.249" y1="18.861" x2="23.899" y2="15.744"/><line class="skv12-led-segment" x1="28.34" y1="12.776" x2="32.617" y2="10.597"/><line class="skv12-led-segment" x1="37.628" y1="8.748" x2="42.296" y2="7.628"/><line class="skv12-led-segment" x1="47.6" y1="7" x2="52.4" y2="7"/><line class="skv12-led-segment" x1="57.704" y1="7.628" x2="62.372" y2="8.748"/><line class="skv12-led-segment" x1="67.383" y1="10.597" x2="71.66" y2="12.776"/><line class="skv12-led-segment" x1="76.101" y1="15.744" x2="79.751" y2="18.861"/><line class="skv12-led-segment" x1="83.377" y1="22.784" x2="86.198" y2="26.667"/><line class="skv12-led-segment" x1="88.808" y1="31.327" x2="90.645" y2="35.762"/><line class="skv12-led-segment" x1="92.095" y1="40.903" x2="92.846" y2="45.644"/><line class="skv12-led-segment" x1="93.056" y1="50.981" x2="92.679" y2="55.766"/><line class="skv12-led-segment" x1="91.637" y1="61.005" x2="90.154" y2="65.57"/><line class="skv12-led-segment" x1="87.918" y1="70.421" x2="85.41" y2="74.514"/><line class="skv12-led-segment" x1="82.103" y1="78.709" x2="78.709" y2="82.103"/></g></svg><span class="skv12-pointer sk-dial-needle"></span><input id="skSpread" type="range" min="0" max="180" step="1" value="60" aria-description="Drag up/down, arrow keys or double-click to reset"/></span><output class="skv12-value" id="skSpreadValue"></output></label><label class="skv12-rotary sk-rotary"><span class="skv12-caption sk-param-name">HEAD YAW</span><span class="skv12-knob sk-dial sk-dial-bipolar"><span class="skv12-well"></span><span class="skv12-knob-body"><span class="skv12-cap sk-dial-cap"><img draggable="false" alt="" src="assets/sonku-v12-knob.png"></span></span><svg viewBox="0 0 100 100" aria-hidden="true"><g class="skv12-arc sk-dial-track"><line class="skv12-led-segment" x1="21.291" y1="82.103" x2="17.897" y2="78.709"/><line class="skv12-led-segment" x1="14.59" y1="74.514" x2="12.082" y2="70.421"/><line class="skv12-led-segment" x1="9.846" y1="65.57" x2="8.363" y2="61.005"/><line class="skv12-led-segment" x1="7.321" y1="55.766" x2="6.944" y2="50.981"/><line class="skv12-led-segment" x1="7.154" y1="45.644" x2="7.905" y2="40.903"/><line class="skv12-led-segment" x1="9.355" y1="35.762" x2="11.192" y2="31.327"/><line class="skv12-led-segment" x1="13.802" y1="26.667" x2="16.623" y2="22.784"/><line class="skv12-led-segment" x1="20.249" y1="18.861" x2="23.899" y2="15.744"/><line class="skv12-led-segment" x1="28.34" y1="12.776" x2="32.617" y2="10.597"/><line class="skv12-led-segment" x1="37.628" y1="8.748" x2="42.296" y2="7.628"/><line class="skv12-led-segment" x1="47.6" y1="7" x2="52.4" y2="7"/><line class="skv12-led-segment" x1="57.704" y1="7.628" x2="62.372" y2="8.748"/><line class="skv12-led-segment" x1="67.383" y1="10.597" x2="71.66" y2="12.776"/><line class="skv12-led-segment" x1="76.101" y1="15.744" x2="79.751" y2="18.861"/><line class="skv12-led-segment" x1="83.377" y1="22.784" x2="86.198" y2="26.667"/><line class="skv12-led-segment" x1="88.808" y1="31.327" x2="90.645" y2="35.762"/><line class="skv12-led-segment" x1="92.095" y1="40.903" x2="92.846" y2="45.644"/><line class="skv12-led-segment" x1="93.056" y1="50.981" x2="92.679" y2="55.766"/><line class="skv12-led-segment" x1="91.637" y1="61.005" x2="90.154" y2="65.57"/><line class="skv12-led-segment" x1="87.918" y1="70.421" x2="85.41" y2="74.514"/><line class="skv12-led-segment" x1="82.103" y1="78.709" x2="78.709" y2="82.103"/></g></svg><span class="skv12-pointer sk-dial-needle"></span><input id="skHeadYaw" type="range" min="-180" max="180" step="1" value="0" aria-description="Turn listener left/right; double-click to center" aria-label="Head yaw"/></span><output class="skv12-value" id="skYawValue"></output></label><label class="skv12-rotary sk-rotary"><span class="skv12-caption sk-param-name">OUTPUT GAIN</span><span class="skv12-knob sk-dial"><span class="skv12-well"></span><span class="skv12-knob-body"><span class="skv12-cap sk-dial-cap"><img draggable="false" alt="" src="assets/sonku-v12-knob.png"></span></span><svg viewBox="0 0 100 100" aria-hidden="true"><g class="skv12-arc sk-dial-track"><line class="skv12-led-segment" x1="21.291" y1="82.103" x2="17.897" y2="78.709"/><line class="skv12-led-segment" x1="14.59" y1="74.514" x2="12.082" y2="70.421"/><line class="skv12-led-segment" x1="9.846" y1="65.57" x2="8.363" y2="61.005"/><line class="skv12-led-segment" x1="7.321" y1="55.766" x2="6.944" y2="50.981"/><line class="skv12-led-segment" x1="7.154" y1="45.644" x2="7.905" y2="40.903"/><line class="skv12-led-segment" x1="9.355" y1="35.762" x2="11.192" y2="31.327"/><line class="skv12-led-segment" x1="13.802" y1="26.667" x2="16.623" y2="22.784"/><line class="skv12-led-segment" x1="20.249" y1="18.861" x2="23.899" y2="15.744"/><line class="skv12-led-segment" x1="28.34" y1="12.776" x2="32.617" y2="10.597"/><line class="skv12-led-segment" x1="37.628" y1="8.748" x2="42.296" y2="7.628"/><line class="skv12-led-segment" x1="47.6" y1="7" x2="52.4" y2="7"/><line class="skv12-led-segment" x1="57.704" y1="7.628" x2="62.372" y2="8.748"/><line class="skv12-led-segment" x1="67.383" y1="10.597" x2="71.66" y2="12.776"/><line class="skv12-led-segment" x1="76.101" y1="15.744" x2="79.751" y2="18.861"/><line class="skv12-led-segment" x1="83.377" y1="22.784" x2="86.198" y2="26.667"/><line class="skv12-led-segment" x1="88.808" y1="31.327" x2="90.645" y2="35.762"/><line class="skv12-led-segment" x1="92.095" y1="40.903" x2="92.846" y2="45.644"/><line class="skv12-led-segment" x1="93.056" y1="50.981" x2="92.679" y2="55.766"/><line class="skv12-led-segment" x1="91.637" y1="61.005" x2="90.154" y2="65.57"/><line class="skv12-led-segment" x1="87.918" y1="70.421" x2="85.41" y2="74.514"/><line class="skv12-led-segment" x1="82.103" y1="78.709" x2="78.709" y2="82.103"/></g></svg><span class="skv12-pointer sk-dial-needle"></span><input id="skTrim" type="range" min="-24" max="12" step="0.5" value="-2.5" aria-description="Gain in dB (-24 to +12). Double-click for unity 0 dB."/></span><output class="skv12-value" id="skTrimValue"></output></label></div></div>
<div class="skv12-right sk-controls"><div class="skv12-instrument-label"><span>MOTION CONTROL</span></div><button type="button" id="skUpgrade" class="skv12-key sk-upgrade" hidden aria-description="Switch the saved legacy sound to the current engine. Audio will change only after native acceptance.">Use current spatial sound</button><div class="skv12-transport sk-buttons"><button class="skv12-key" id="skMotion" aria-pressed="true"><i class="skv12-led"></i><span>ORBIT</span></button><button class="skv12-key" id="skDirection" aria-pressed="true"><i class="skv12-led"></i><span>CLOCKWISE</span></button></div><section class="skv12-module sk-space-panel" aria-label="Space controls"><div class="skv12-module-head"><h2>SPACE</h2><output id="skSpaceText" class="skv12-space-val">28.8 × 28.8 m</output></div><div class="skv12-rooms-wrap"><div class="skv12-rooms sk-space-options" role="group" aria-label="Room size"><button class="skv12-key" data-sk-room="0" aria-pressed="false"><i class="skv12-led"></i>OFF</button><button class="skv12-key" data-sk-room="1" aria-pressed="false"><i class="skv12-led"></i>SQUARE</button><button class="skv12-key" data-sk-room="2" aria-pressed="false"><i class="skv12-led"></i>CHAMBER</button><button class="skv12-key" data-sk-room="3" aria-pressed="true"><i class="skv12-led"></i>LARGE</button></div></div><div class="skv12-divider"></div><div class="skv12-sliders"><label class="skv12-fader sk-space-slider" for="skDistance">DISTANCE <output id="skDistanceValue">1.6 m</output><input id="skDistance" type="range" min="1.6" max="10" step="0.1" value="1.6"/></label><label class="skv12-fader sk-space-slider" id="skElevationRow" for="skElevation" hidden>ELEVATION <output id="skElevationValue">0.0°</output><input id="skElevation" type="range" min="-30" max="45" step="0.1" value="0" aria-label="Direct source elevation in degrees" aria-description="Measured binaural source height · native experimental schema v3 only"/></label><label class="skv12-fader sk-space-slider" id="skHrtfAlignRow" for="skHrtfAlign" hidden>EAR ALIGN <output id="skHrtfAlignValue">0.0°</output><input id="skHrtfAlign" type="range" min="-30" max="20" step="0.1" value="0" aria-label="Calibrate headphone HRTF perceived elevation, not physical XYZ source height" aria-description="Ear-level alignment: changes measured KEMAR spectral angle, not room speaker height"/></label><label class="skv12-fader sk-space-slider" for="skReflections">REFLECTIONS <output id="skReflectionsValue">55%</output><input id="skReflections" type="range" min="0" max="100" step="1" value="55" aria-description="First-wall reflections level, 0 is dry"/></label><label class="skv12-fader sk-space-slider" for="skAmbience">REVERB <output id="skAmbienceValue">30%</output><input id="skAmbience" type="range" min="0" max="100" step="1" value="30"/></label></div></section></div></div></div></div><footer class="sk-status"><span id="skMode" class="sk-sr">VISUAL PREVIEW</span><span id="skHint" role="status">No browser audio</span></footer>`;
const $=id=>root.querySelector("#"+id);
// Permanent HTML sprites, ordered by camera depth without reparenting.
const speakerNodes=[...root.querySelectorAll("#skMap .sk-src")];
const speakerCache=[{},{}];
let lastSpeakerYaw=null,lastAzAt=-Infinity,previousAz="";
const visualReduce=matchMedia("(prefers-reduced-motion: reduce)");
function paintSlider(el){
 const min=Number(el.min),max=Number(el.max),value=Number(el.value);
 const p=max>min?Math.max(0,Math.min(1,(value-min)/(max-min))):0;
 el.style.setProperty("--sk-fill",(p*100).toFixed(2)+"%");
}
root.addEventListener("input",e=>{
 if(e.target.matches(".sk-space-slider input[type=range]"))paintSlider(e.target);
});
const mount=()=>{if(!root.isConnected)document.body.append(root)};
if(document.readyState==="loading")document.addEventListener("DOMContentLoaded",mount,{once:true});else mount();
let current=null,accepted=defaults(),draft=defaults(),pending=null,latest=null,
 xyzCapable=false,p83Capable=false,p84Capable=false,p85Capable=false,p86Capable=false,p87Capable=false,p88Capable=false,p89Capable=false,p90Capable=false,p91p92Capable=false,p94Capable=false,p95Capable=false,p96Capable=false,p97Capable=false,p98Capable=false,p99Capable=false,musicSafeStereo=false,p8TransparentBass=false,p82MultibandRoom=false,
 readId="",readSentAt=0,seq=1,clock=null,frame=null,observed=0,observedAt=0,
 drag=null,dialDrag=null,rangeEdits=new Set(),gestureStart=new Map(),
 visualPhase=0,visualAt=0,liveTimer=null,lastLiveAt=0;
let lastSpeakerPhase=null,lastSpeakerSpread=null;
function syncPower(){
 const p=$("skPower");
 if(!current){
  p.dataset.fxState="unknown";p.disabled=true;
  return;
 }
 const n=snapshot(),id=window.__ARMIX_NATIVE_M2__?.nativeIdFor?.(current.track);
 const lane=n?.graph?.channels?.find(x=>x.id===id);
 const insert=lane?.inserts?.[current.slot];
 const globalOff=n?.raw?.globalFxBypassed===true;
 const state=!native()?
  (current.track?.slotBypass?.[current.slot]?"off":"on"):
  (!lane||typeof lane.fxRackBypassed!=="boolean"||
    !insert||insert.catalogId!==ID||typeof insert.bypassed!=="boolean"?"unknown":
    (lane.fxRackBypassed||globalOff)?"rack-off":insert.bypassed?"off":"on");
 const previous=root.dataset.fxState;
 // The native insert does not render PCM/advance azimuth while bypassed.
 // Freeze the LAST rendered pose; do not keep extrapolating an absent PCM
 // clock, and do not PLL-correct stale observed azimuth upon re-enable.
 // Avoid resetting visual phase on every 250ms status poll.
 if(previous!==state){
  visualAt=0;
  if(state!=="on")observedAt=0;
  p.dataset.fxState=state;
  p.disabled=state==="unknown"||state==="rack-off";
  p.setAttribute("aria-pressed",String(state==="on"));
 p.ariaDescription=state==="on"?"SONKU ON · click to bypass this insert":
    state==="off"?"SONKU BYPASSED · click to enable":
    state==="rack-off"?"FX RACK DISABLED · enable rack first":
    "SONKU STATE UNAVAILABLE · waiting for native readback";
 p.setAttribute("aria-label",p.ariaDescription);
  root.dataset.fxState=state;
 }
 const screen=$("skScreenState"),label=state==="on"?(draft.moving?"ORBIT ACTIVE":"STATIC FIELD"):state==="off"?"BYPASSED":state==="rack-off"?"RACK BYPASSED":"UNAVAILABLE";
 if(screen.textContent!==label)screen.textContent=label;

}
const context=()=>{
 if(!current||!native())return null;
 const s=snapshot(),id=window.__ARMIX_NATIVE_M2__?.nativeIdFor?.(current.track);
 const ch=s?.graph?.channels?.find(x=>x.id===id);
 const fx=ch?.inserts?.[current.slot];
 if(!(s?.admitted||s?.logical)||!id||fx?.catalogId!==ID||!fx?.id ||
     (current.instanceId&&current.instanceId!==fx.id))return null;
 return {channelId:id,slot:current.slot,instanceId:fx.id,
  deviceEpoch:s.logical?"0":s.device.epoch,
  ...(s.logical?{workspaceToken:s.workspaceToken}:{}),graphRevision:s.graph.revision};
};
// Readbacks carry a running phase even when every control is unchanged.
 // Keep this key at control cadence, never inside rAF. Include capability
 // and transaction state because identical settings alone are insufficient.
let lastControlKey=null;
// Logical snapshots instantiate an isolated processor on CONTROL. Keep a
// bounded fallback refresh for external edits, with immediate reads after
// identity changes or ACK. Never use that offline readback as a PCM clock.
let logicalReadKey="",logicalReadAt=-Infinity;
function logicalSnapshotKey(c){
 return c.workspaceToken===undefined?"":JSON.stringify([
  c.channelId,c.slot,c.instanceId,c.workspaceToken,c.graphRevision]);
}
function controlKey(){
 return JSON.stringify([draft,Boolean(pending),Boolean(pending?.timedOut),
  Boolean(pending?.holdOrbitPhase),Boolean(current),native(),Boolean(context()),
  xyzCapable,p83Capable,p84Capable,p85Capable,p86Capable,p87Capable,p88Capable,
  p89Capable,p90Capable,p91p92Capable,p94Capable,p95Capable,p96Capable,p97Capable,
  p98Capable,p99Capable,musicSafeStereo,p8TransparentBass,p82MultibandRoom,
  Boolean(drag),...rangeEdits]);
}
// Ordinary scalar SET/ACK/readback is not a capability or recovery transition.
// Keep the preset label stable while the speaker gesture owns its draft.
function presetAvailable(s){
 return !!(p91p92Capable&&s.renderMode===9&&current&&context()&&
  !pending?.timedOut);
}
function renderPresetPicker(s){
 const presetPicker=$("skPreset");
 const disabled=!presetAvailable(s);
 if(presetPicker.disabled!==disabled)presetPicker.disabled=disabled;
 // Older schemas cannot advertise the P9.9-only default scene.
 const defaultOrbitOption=presetPicker.querySelector('option[value="orbitStage"]');
 if(defaultOrbitOption&&defaultOrbitOption.disabled!==!p99Capable)defaultOrbitOption.disabled=!p99Capable;
 const factoryName=p91p92Capable?
  (!disabled&&drag?drag.presetValue:matchFactoryPreset(s,p99Capable)):"CUSTOM";
 if(presetPicker.value!==factoryName)presetPicker.value=factoryName;
}
function render(){
 const s=draft;
 // A timed-out request may still be queued in the native audio callback.
 // Never replay it or let another control write race it. Keep Close/Power
 // reachable so the user can recover an unavailable device.
 const recovering=Boolean(pending?.timedOut);
 // A normal transport ACK is not a capability loss. Keep the current
 // accepted controls visually stable; capture-phase admission below owns
 // the short transaction fence. Only real timeout recovery uses inert.
 const stage=root.querySelector(".sk-stage"),controls=root.querySelector(".sk-controls");
 if(stage.inert!==recovering)stage.inert=recovering;
 if(controls.inert!==recovering)controls.inert=recovering;
 root.dataset.recovering=String(recovering);
 // Header identity is always authoritative, including v2 native, reconnect
 // and logical sessions. A missing capability must never unlock presets.
 syncPower();
 renderPresetPicker(s);

 // Latest native renderer is the normal product experience. Preserve any
 // restored mode exactly; offer an explicit upgrade only for legacy sessions
 // on a capable host. Never silently change saved audio or expose test menus.
 $("skUpgrade").hidden=!(p90Capable&&s.renderMode!==9);
 $("skUpgrade").disabled=Boolean(pending)||!context();
 // Mode 0 has no world/head transform.
 $("skHeadYaw").disabled=native() && (!(p83Capable||p84Capable||p90Capable)||s.renderMode===0);
 $("skHeadYaw").ariaDescription=$("skHeadYaw").disabled?
  "Head yaw requires the current spatial renderer":"Turn listener left/right; double-click to center";
 const rawYaw=s.headYawDegrees??0;
 const yaw=rawYaw>=-180&&rawYaw<=180?rawYaw:((rawYaw+540)%360)-180;
 speakerNodes[1].style.display=p83Capable&&s.renderMode===1?"none":"";
 for(const [id,label,pressed] of [
  ["skMotion",s.moving?"Orbit enabled":"Static position",s.moving],
  ["skDirection",s.clockwise?"Clockwise rotation":"Counterclockwise rotation",s.clockwise]]){
  const button=$(id);
  if(button.getAttribute("aria-label")!==label)button.setAttribute("aria-label",label);
  if(button.getAttribute("aria-pressed")!==String(pressed))button.setAttribute("aria-pressed",String(pressed));
 }
 const vals=[["skSpeed",s.revolutionSeconds,"skSpeedValue",s.revolutionSeconds.toFixed(1)+" s"],
  ["skSpread",s.stereoSpreadDegrees,"skSpreadValue",Math.round(s.stereoSpreadDegrees)+"°"],
  ["skHeadYaw",yaw,"skYawValue",Math.round(yaw)+"°"],
  ["skTrim",toDb(s.outputTrim),"skTrimValue",dbLabel(toDb(s.outputTrim))]];
 for(const [input,value,out,label] of vals){
  const el=$(input);el.value=String(value);$(out).textContent=label;
  const min=Number(el.min),max=Number(el.max);
  const p=Math.max(0,Math.min(1,(value-min)/(max-min)));
  const dial=el.closest(".sk-dial");
  const sweep=p*270;
  dial.style.setProperty("--sk-sweep",sweep.toFixed(2)+"deg");
  dial.style.setProperty("--sk-needle",(sweep-135).toFixed(2)+"deg");
  dial.style.setProperty("--deg",(sweep-135)+"deg");
  const idx=Math.round(p*20),low=input==="skHeadYaw"?Math.min(10,idx):0,high=input==="skHeadYaw"?Math.max(10,idx):idx;
  dial.querySelectorAll(".skv12-led-segment").forEach((seg,j)=>seg.classList.toggle("skv12-lit",j>=low&&j<=high&&(input==="skHeadYaw"||p>0)));
  // Same angular coordinate for both pointer and bipolar arc. Zero is
  // twelve o'clock, not the counter-clockwise end of a unipolar knob.
  if(input==="skHeadYaw"){
   dial.style.setProperty("--sk-arc-start",Math.min(135,sweep).toFixed(2)+"deg");
   dial.style.setProperty("--sk-arc-end",Math.max(135,sweep).toFixed(2)+"deg");
  }
 }
 // ROOM is one typed native scene, never a browser audio simulator.
 root.querySelectorAll("[data-sk-room]").forEach(el=>{
  el.setAttribute("aria-pressed",
   String(Number(el.dataset.skRoom)===s.spacePreset));
 });
 const sizeLabels=["DIRECT ONLY","7.2 × 7.2 m","14.4 × 14.4 m","28.8 × 28.8 m"];
 $("skSpaceText").textContent=sizeLabels[s.spacePreset];
 const distance=$("skDistance"),max=roomMaxDistance[s.spacePreset];
 distance.max=String(max);
 distance.disabled=s.spacePreset===0;
 // Native readback may arrive while the pointer is held. Never send the
 // slider thumb back to the last ACK while the operator is editing.
 if(!rangeEdits.has("skDistance"))
  distance.value=String(Math.min(max,s.sourceDistanceMeters));
 $("skDistanceValue").textContent=s.sourceDistanceMeters.toFixed(1)+" m";
 // Never expose a nonfunctional XYZ control in the publicly compiled
 // v2-only application; the actual native snapshot controls capability.
 const elevationRow=$("skElevationRow"),elevation=$("skElevation");
 elevationRow.hidden=!xyzCapable;
 if(xyzCapable){
  const limits=elevationLimits(s);
  elevation.min=String(limits.min);elevation.max=String(limits.max);
  if(!rangeEdits.has("skElevation"))elevation.value=String(s.directElevationDegrees);
  $("skElevationValue").textContent=s.directElevationDegrees.toFixed(1)+"°";
 }
 const alignRow=$("skHrtfAlignRow"),align=$("skHrtfAlign");
 alignRow.hidden=!(p88Capable&&(s.renderMode===7||s.renderMode===8||s.renderMode===9));
 if(!alignRow.hidden){
  const min=Math.max(-30,-40-s.directElevationDegrees);
  const max=Math.min(20,60-s.directElevationDegrees);
  align.min=String(min);align.max=String(max);
  if(!rangeEdits.has("skHrtfAlign"))align.value=String(s.hrtfElevationTrimDegrees);
  $("skHrtfAlignValue").textContent=(s.hrtfElevationTrimDegrees>=0?"+":"")+s.hrtfElevationTrimDegrees.toFixed(1)+"°";
 }
 root.querySelector(".sk-stage-caption").textContent=
   p99Capable&&s.renderMode===9&&s.sceneVoicing>0?
    "VOCAL BODY + CENTER CLARITY · ROOM-COUPLED REFLECTIONS · VENUE LOCKED":
   p98Capable&&s.renderMode===9?
    "SIGNATURE / CINEMA / STUDIO VOICING · VENUE P9.7 PRESERVED":
    p97Capable&&s.renderMode===9?
    "IMMERSIVE STAGE · BASS IMPACT · CENTER PRESENCE · EARLY AIR":
    p96Capable&&s.renderMode===9?
    "IMMERSIVE STAGE · REINFORCED BASS + AIR · CINEMA / VENUE":
    p95Capable&&s.renderMode===9?
    "IMMERSIVE SPATIAL · MUSIC PRESENCE · WORLD BASS · CINEMA / VENUE":
    p94Capable&&s.renderMode===9?
    "LATEST SPATIAL · FRONT/REAR DEPTH · MUSIC FIDELITY · WORLD BASS":
    p91p92Capable&&s.renderMode===9?
    "P9.1 + P9.2 · MUSIC FIDELITY · WORLD BASS · ROOM MODES · FAT REQUIRED":
    p90Capable&&s.renderMode===9?
    "P9.0 · MEASURED TWIN-SPEAKER HRIR · HEADPHONE FAT REQUIRED":
    p89Capable&&s.renderMode===8?
    "P8.9 ROOM-ANCHORED STEREO · DIRECT MUSICAL BODY PRESERVED · FAT REQUIRED":
    p88Capable&&s.renderMode===7?
   "P8.8 EAR-LEVEL HRTF ALIGNMENT · PHYSICAL XYZ INDEPENDENT · FAT REQUIRED":
   p87Capable&&s.renderMode===6?
   "P8.7 FOCUSED MUSIC · DIRECT AIR + DIFFUSE LF BODY · FAT REQUIRED":
   p86Capable&&s.renderMode===5?
   "P8.6 FOCUSED HORIZONTAL SOURCES · CONTROLLED ROOM · HEADPHONE FAT REQUIRED":
   p85Capable&&s.renderMode===4?
   "P8.5 WORLD-LOCKED MUSIC MID · EXPERIMENT · HEADPHONE FAT REQUIRED":
   p84Capable&&s.renderMode===3?
   "P8.4 FUSED HRIR · MUSIC-FIRST RESEARCH · NOT DEARVR QUALIFIED":
   p83Capable&&s.renderMode===2?
  (s.musicCompatibleLowFrequency?"P8.3 MUSIC LF480 · SOURCE-POSITIONED COMPROMISE":
    "P8.3 PHYSICAL 2×2 · MEASURED HRIR"):
  p83Capable&&s.renderMode===1?"P8.3 MONO OBJECT · LEFT INPUT":
  p82MultibandRoom
  ?"HEADPHONES · P8.2 SIX-WALL 3-BAND ROOM · EXPERIMENT"
  :p8TransparentBass?"HEADPHONES · P8 STEREO BASS + MEASURED 3D HRTF · EXPERIMENT"
  :musicSafeStereo?"HEADPHONES · MEASURED CENTER 3D HRTF + MUSIC SIDE · EXPERIMENT"
  :xyzCapable?"HEADPHONES · MEASURED 3D HRIR · 44.1 / 48 kHz"
  :"HEADPHONES · HRIR 0° ELEVATION · 44.1 / 48 kHz";
 $("skSpread").closest("label").querySelector(".sk-param-name").textContent=
  (p83Capable||p84Capable)&&s.renderMode!==0?"SPEAKER ANGLE":
  musicSafeStereo?"SIDE WIDTH":"SPREAD";
 if(!rangeEdits.has("skAmbience"))
  $("skAmbience").value=String(Math.round(s.ambience*100));
 const reflections=$("skReflections");
 if(!rangeEdits.has("skReflections"))
  reflections.value=String(Math.round(s.roomAmount*100));
 reflections.disabled=s.spacePreset===0;
 $("skReflectionsValue").textContent=Math.round(s.roomAmount*100)+"%";
 $("skAmbience").disabled=s.spacePreset===0;
 $("skAmbienceValue").textContent=Math.round(s.ambience*100)+"%";
 for(const slider of root.querySelectorAll(".sk-space-slider input[type=range]"))paintSlider(slider);
 // Only source placement is animated; knobs and input ranges are NOT
 // redrawn at 60 Hz. The native audio callback remains the time authority.
 drawSpeakers();
 $("skMode").textContent=native()?(context()?
  (p99Capable&&s.renderMode===9&&s.sceneVoicing>0?
     "NATIVE IMMERSIVE · MUSICAL VOCAL DEPTH · REAL STAGE":
   p98Capable&&s.renderMode===9?"NATIVE IMMERSIVE · SCENE VOICING · VENUE LOCKED":
   p97Capable&&s.renderMode===9?"NATIVE IMMERSIVE · STAGE IMPACT + EXTERNAL AIR":
   p96Capable&&s.renderMode===9?"NATIVE IMMERSIVE · STAGE BASS + AIR":
   p95Capable&&s.renderMode===9?"NATIVE IMMERSIVE · MUSIC PRESENCE · WORLD BASS":
   p94Capable&&s.renderMode===9?"NATIVE IMMERSIVE SPATIAL · WORLD BASS":
   p91p92Capable&&s.renderMode===9?"NATIVE P9.1+P9.2 WORLD BASS · FAT":
   p90Capable&&s.renderMode===9?"NATIVE P9.0 TRUE EXTERNAL · TEST":
   p89Capable&&s.renderMode===8?"NATIVE P8.9 STEREO + ROOM · TEST":
    p88Capable&&s.renderMode===7?"NATIVE P8.8 EAR ALIGN + DISTANCE · TEST":
    p87Capable&&s.renderMode===6?"NATIVE P8.7 MUSICAL AIR + BODY · TEST":
   p86Capable&&s.renderMode===5?"NATIVE P8.6 HORIZONTAL FOCUS · TEST":
   p85Capable&&s.renderMode===4?"NATIVE P8.5 WORLD COHERENCE · TEST":
   p84Capable&&s.renderMode===3?"NATIVE P8.4 MUSIC FUSION · TEST":
    p83Capable&&s.renderMode!==0?"NATIVE P8.3 SPEAKERS · RESEARCH":
   p82MultibandRoom?"NATIVE P8.2 ROOM · RESEARCH":
   p8TransparentBass?"NATIVE P8 ACOUSTICS · RESEARCH":
   musicSafeStereo?"NATIVE MUSIC SAFE · RESEARCH":"NATIVE HRTF"):
  "NATIVE UNAVAILABLE"):"VISUAL ONLY · NO AUDIO";
 lastControlKey=controlKey();
 syncVisualFrame();
}
function paintAz(phase,yaw,time){
 if(time!==undefined&&time-lastAzAt<125)return;
 if(time!==undefined)lastAzAt=time;
 const az=String(Math.round(angle(phase-yaw))%360).padStart(3,"0");
 if(az!==previousAz){$("skAzimuth").textContent="AZ "+az+"°";previousAz=az;}
}
// Two reusable projection records; DOM diagnostics run at UI cadence.
const speakerPose=[{i:0},{i:1}];
let compositorOrbit=null,compositorUnavailable=false;
function speakerTransform(p){
 const g=sceneGeometry;
 return `translate3d(${(p.x/g.sw*100-50).toFixed(4)}%, ${(p.y/g.sh*100-50).toFixed(4)}%, 0) scale(${p.scale.toFixed(5)})`;
}
function orbitKeyframes(spread,yaw,direction){
 const pair=[{i:0},{i:1}],keys=[[],[]];
 // Half-degree samples preserve the approved projected path at all speeds.
 // Only two transform animations, allocated on orbit configuration changes.
 for(let k=0;k<=720;k++){
  projectPair(direction*k*.5,spread,yaw,pair);
  for(let i=0;i<2;i++)keys[i].push({offset:k/720,transform:speakerTransform(pair[i])});
 }
 return keys;
}
let lastMetadataAt=-Infinity;
function drawSpeakers(time){
 const s=draft,phase=s.moving?visualPhase:s.startAzimuthDegrees,yaw=s.headYawDegrees??0;
 const changed=phase!==lastSpeakerPhase||s.stereoSpreadDegrees!==lastSpeakerSpread||yaw!==lastSpeakerYaw;
 const metadataDue=time===undefined||time-lastMetadataAt>=125;
 if(changed){
  lastSpeakerPhase=phase;lastSpeakerSpread=s.stereoSpreadDegrees;lastSpeakerYaw=yaw;
  projectPair(phase,s.stereoSpreadDegrees,yaw,speakerPose);
 }
 const g=sceneGeometry;
 for(let i=0;i<2;i++){
  const p=speakerPose[i],n=speakerNodes[i],cache=speakerCache[i];
  if(changed){
   // In orbit the compositor owns transform; never write the same
   // animation through the DOM at refresh rate. Keep depth ordering exact
   // at every main-thread observation, including interactive/static poses.
   if(!compositorOrbit){
    const transform=speakerTransform(p);
    if(cache.transform!==transform){n.style.transform=transform;cache.transform=transform;}
   }
   if(cache.z!==p.z){n.style.zIndex=String(p.z);cache.z=p.z;}
  }
  if(metadataDue){
   const world=angle(phase+(i?1:-1)*s.stereoSpreadDegrees/2),value=String(Math.round(world>180?world-360:world));
   if(cache.val!==value){n.setAttribute("aria-valuenow",value);n.setAttribute("aria-valuetext",value+"°");cache.val=value;}
   const depth=p.depth>=0?"far":"near";
   if(n.dataset.depth!==depth)n.dataset.depth=depth;
   const anchorX=g.cx+g.rx*Math.sin(p.deg*Math.PI/180)*p.scale,anchorY=g.cy-g.ry*p.depth*p.scale;
   const metadata={acousticX:anchorX.toFixed(2),acousticY:anchorY.toFixed(2),visualX:p.x.toFixed(2),visualY:p.y.toFixed(2),depthFactor:p.depth.toFixed(4)};
   for(const [key,v] of Object.entries(metadata))if(n.dataset[key]!==v)n.dataset[key]=v;
  }
 }
 if(metadataDue&&time!==undefined)lastMetadataAt=time;
 paintAz(phase,yaw,time);
}
// rAF is a VISUAL interpolator, not an audio clock or optimistic DSP ACK.
// A bounded phase-locked correction follows the real native callback without
// teleporting at each ~250ms readback. Only sprite transforms and changed
// depth order are painted at display cadence.
function canAnimate(){
 return !root.hidden && !document.hidden && !!current &&
  draft.moving && !drag && !visualReduce.matches && root.dataset.fxState==="on";
}
function stopOrbitCompositor(){
 if(!compositorOrbit)return;
 for(const a of compositorOrbit.animations)a.cancel();
 compositorOrbit=null;
 // Restore the exact inline static pose even if the last observation
 // had identical phase. No animations survive close, bypass or drag.
 lastSpeakerPhase=null;
}
function compositorPhase(orbit){
 const time=orbit.animations[0].currentTime;
 return typeof time==="number"&&Number.isFinite(time)?
  angle(orbit.direction*time/orbit.duration*360):null;
}
function ensureOrbitCompositor(){
 if(compositorUnavailable||!speakerNodes.every(n=>typeof n.animate==="function"))return false;
 const direction=draft.clockwise?1:-1,duration=draft.revolutionSeconds*1000;
 const key=[draft.stereoSpreadDegrees,draft.headYawDegrees??0,direction,duration].join("|");
 if(compositorOrbit&&compositorOrbit.key===key&&visualAt)return true;
 // A reset (first authoritative readback, transport ACK, reconnect) owns
 // visualPhase. For a regular parameter edit keep the displayed phase.
 if(compositorOrbit&&visualAt){
  const phase=compositorPhase(compositorOrbit);
  if(phase!==null)visualPhase=phase;
 }
 stopOrbitCompositor();
 const animations=[];
 try{
  const keys=orbitKeyframes(draft.stereoSpreadDegrees,draft.headYawDegrees??0,direction);
  const start=angle(direction*visualPhase)/360*duration;
  for(let i=0;i<2;i++){
   const a=speakerNodes[i].animate(keys[i],{duration,iterations:Infinity,easing:"linear"});
   animations.push(a);
   if(typeof a.updatePlaybackRate!=="function")throw Error("No continuous playback-rate support");
   a.currentTime=start;
  }
  // Both effects share one document timeline origin; avoid a separate
  // initial phase per sprite. Keep the currentTime fallback for older hosts.
  const timelineTime=document.timeline?.currentTime;
  if(typeof timelineTime==="number"&&Number.isFinite(timelineTime))
   for(const a of animations)a.startTime=timelineTime-start;
  compositorOrbit={animations,direction,duration,key,rate:1,lastObservation:null};
  return true;
 }catch{
  for(const a of animations)a.cancel();
  compositorUnavailable=true; // deterministic old visual path, not a retry loop
  return false;
 }
}
function syncVisualFrame(){
 if(!canAnimate()){
  const active=frame!==null||compositorOrbit!==null;
  if(frame!==null)cancelAnimationFrame(frame);
  stopOrbitCompositor();
  if(active&&current&&!root.hidden&&!document.hidden)drawSpeakers();
  frame=null;visualAt=0;
 }else if(frame===null){
  visualAt=0;frame=requestAnimationFrame(animate);
 }
}
function animate(time){
 frame=null;
 if(!canAnimate()){stopOrbitCompositor();visualAt=0;return;}
 const composited=ensureOrbitCompositor();
 if(visualAt){
  const probe=window.ArSonMixPerf;
  const profile=probe?.active===true;
  const start=profile?performance.now():0;
  const dt=Math.max(0,(time-visualAt)*.001);
  if(profile)probe.sample("sonku.frameInterval",dt*1000);
  const speed=(draft.clockwise?1:-1)*360/draft.revolutionSeconds;
  const presentedPhase=composited?compositorPhase(compositorOrbit):null;
  if(presentedPhase!==null)visualPhase=presentedPhase;
  else visualPhase=angle(visualPhase+speed*dt);
  const fresh=observedAt&&!pending&&time-observedAt<=1500;
  if(fresh){
   const expected=angle(observed+(time-observedAt)*.001*speed);
   const error=((expected-visualPhase+540)%360)-180;
   if(profile)probe.sample("sonku.phaseErrorDegrees",Math.abs(error));
   // Bound slew in degrees/second, independent of refresh rate. A delayed
   // frame advances elapsed orbit time but cannot apply a large PLL jump.
   // An absolute 90 deg/s limit could reverse a 30 deg/s orbit. Bound
   // correction to 20% of the requested speed, so direction cannot reverse
   // or stall, even if a readback is delayed or crosses 0/360.
   const correction=error*(1-Math.exp(-dt/.32)),limit=Math.abs(speed)*.2*Math.min(dt,.08);
   if(!composited)visualPhase=angle(visualPhase+Math.max(-limit,Math.min(limit,correction)));
   else if(compositorOrbit.lastObservation!==observedAt){
    // One bounded slew update per NEW native phase observation, not a
    // second control loop every 125 ms over the same old receipt.
    // Smooth the rate change; never jump currentTime or reverse direction.
    const target=1+Math.max(-.2,Math.min(.2,error/(speed*.32)));
    const rate=compositorOrbit.rate+Math.max(-.025,Math.min(.025,(target-compositorOrbit.rate)*.5));
    if(Math.abs(rate-compositorOrbit.rate)>=.002){
     for(const a of compositorOrbit.animations)a.updatePlaybackRate(rate);
     compositorOrbit.rate=rate;
    }
    compositorOrbit.lastObservation=observedAt;
   }
  }else if(composited&&!pending&&(!observedAt||time-observedAt>1500)&&compositorOrbit.rate!==1){
   // A short SET/ACK is not a lost clock. Retain speed through it;
   // truly stale PCM observations relax to the nominal orbit once.
   for(const a of compositorOrbit.animations)a.updatePlaybackRate(1);
   compositorOrbit.rate=1;
  }
  const drawStart=profile?performance.now():0;
  drawSpeakers(time);
  if(profile){
   probe.sample("sonku.drawMs",performance.now()-drawStart);
   probe.sample("sonku.frameWorkMs",performance.now()-start);
  }
  }
  visualAt=time;
 frame=requestAnimationFrame(animate);
}
document.addEventListener("visibilitychange",syncVisualFrame);
visualReduce.addEventListener("change",syncVisualFrame);
function hint(s){
 $("skHint").textContent=s;
 // Keep accepted/pending diagnostics accessible without a noisy footer.
 // Real failures and the browser no-audio warning remain visibly distinct.
 root.dataset.attention=String(/REJECTED|NOT APPLIED|NOT ACCEPTED|TIMEOUT|UNAVAILABLE|NO AUDIO|NO DSP/i.test(s));
}
function requestSnapshot(force=false){
 const c=context();if(!c)return;
 const now=performance.now(),key=logicalSnapshotKey(c);
 // Only idle logical refreshes are coalesced. ACK/recovery and identity
 // changes still request exact readback immediately. Never skip live PCM.
 if(!force&&!pending&&key&&key===logicalReadKey&&now-logicalReadAt<2000)return;
 // Avoid replacing an unanswered request at each 250ms render tick.
 if(!force && readId && now-readSentAt<1500)return;
 readId="sk-read-"+String(Date.now())+"-"+(++seq);
 readSentAt=now;
 backend().emitEvent("arMixAction",{action:"nativeSonKuSnapshot",requestId:readId,...c});
}
// One reusable CONTROL gesture publisher for every SonKu slider, knob,
// keyboard nudge and SVG speaker. The JUCE PCM callback still owns audio.
// Limit UI→native emissions to <= 25Hz. At most ONE change in flight, with
// latest-wins coalescing; ACK + accepted snapshot remain mandatory before
// issuing the next. Never fill the DSP SPSC queue with raw pointer events.
const LIVE_INTERVAL_MS=40;
// Reuse the existing 250ms editor heartbeat; no separate watchdog timer.
const ACK_DEADLINE_MS=3000;
const sameSettings=(a,b)=>a&&b&&Object.keys(defaults()).every(k=>a[k]===b[k]) &&
 (!xyzCapable || a.directElevationDegrees===b.directElevationDegrees) &&
 (!p88Capable || a.hrtfElevationTrimDegrees===b.hrtfElevationTrimDegrees) &&
 (!p98Capable || a.sceneVoicing===b.sceneVoicing) &&
 (!(p83Capable||p84Capable) || (a.renderMode===b.renderMode &&
   a.musicCompatibleLowFrequency===b.musicCompatibleLowFrequency &&
   a.headYawDegrees===b.headYawDegrees));
function send(next,continuous=false,holdOrbitPhase=false){
 next={...next,spatialMix:1};
 if(pending?.timedOut||pending?.holdOrbitPhase||
    (holdOrbitPhase&&(pending||liveTimer!==null||latest||drag||dialDrag||rangeEdits.size))){render();return false;}
 if(!valid(next))return false;
 if(!native()){
  if(holdOrbitPhase){next.startAzimuthDegrees=angle(draft.moving?visualPhase:draft.startAzimuthDegrees);visualPhase=next.startAzimuthDegrees;}
  draft={...next};accepted={...next};hint("BROWSER VISUAL ONLY · NO DSP");render();return true;
 }
 // Motion stays unchanged on screen until native phase is accepted.
 if(!holdOrbitPhase)draft={...next};
 const c=context();
 if(!c){draft={...accepted};hint("NATIVE INSERT NOT ACCEPTED");render();return false;}
 if(pending){
  latest=sameSettings(next,pending.settings)?null:{...next};
  if(!continuous)hint("DSP FOLLOWING · FINAL VALUE PENDING");
  render();return true;
 }
 if(sameSettings(next,accepted)){render();return true;}
 const id="sonku-"+String(Date.now()*1000+(++seq%1000));
 pending={requestId:id,settings:{...next},context:c,ack:false,sentAt:performance.now(),timedOut:false,holdOrbitPhase};
 hint(continuous?"DSP LIVE · AWAITING AUDIO ACK":"DSP QUEUED · AWAITING AUDIO ACK");
 // Orbit is ACK/readback-authoritative and has no optimistic draft.
 // Do not repaint the accepted panel merely to fence a transport SET.
 // The capture-phase gate is synchronous with pending assignment above.
 if(!holdOrbitPhase)render();
 backend().emitEvent("arMixAction",{action:"nativeSonKuSet",requestId:id,...c,settings:next,...(holdOrbitPhase?{holdOrbitPhase:true}:{})});
 return true;
}
function cancelLiveTimer(){
 if(liveTimer!==null){clearTimeout(liveTimer);liveTimer=null;}
}
function liveInput(next){
 next={...next,spatialMix:1};
 if(pending?.timedOut||pending?.holdOrbitPhase){render();return false;}
 if(!valid(next))return false;
 const now=performance.now(),wait=LIVE_INTERVAL_MS-(now-lastLiveAt);
 if(wait<=0){
  cancelLiveTimer();lastLiveAt=now;return send(next,true);
 }
 // The deferred timer owns the newest draft, superseding any older
 // coalesced command. A readback must not flush that older value first.
 latest=null;
 draft={...next};render();
 if(liveTimer===null)liveTimer=setTimeout(()=>{
  liveTimer=null;lastLiveAt=performance.now();
  if(current&&!root.hidden)send({...draft},true);
 },Math.max(0,wait));
 return true;
}
function commitInput(next){
 cancelLiveTimer();lastLiveAt=performance.now();
 return send(next,false);
}
function flushLatest(){
 if(liveTimer!==null)return;
 if(latest){const next=latest;latest=null;
  if(!sameSettings(next,accepted))send(next,true);
 }
}
function serviceNativeTransaction(){
 if(!native()||!context()) {
  if(pending&&!pending.timedOut&&performance.now()-pending.sentAt>=ACK_DEADLINE_MS)
   enterRecovery();
  return;
 }
 if(pending&&!pending.timedOut&&performance.now()-pending.sentAt>=ACK_DEADLINE_MS)
  enterRecovery();
 // An ACK may have arrived while its readback was lost. A missing ACK
 // gets read-only recovery after the deadline, never another SET.
 if(!pending||pending.ack||pending.timedOut)requestSnapshot();
}
function enterRecovery(){
 if(!pending||pending.timedOut)return;
 pending.timedOut=true;
 cancelLiveTimer();latest=null;
 drag=null;dialDrag=null;rangeEdits.clear();gestureStart.clear();
 draft={...accepted};
 hint(pending.ack?"DSP TIMEOUT · RECOVERING READBACK":"DSP TIMEOUT · WAITING FOR ACK");
 render();requestSnapshot(true);
}
function finishFailure(reason){
 cancelLiveTimer();pending=null;latest=null;
 // Native failure is real. Never display false "applied" audio; read back
 // authoritative DSP state, do not retry a stale device/graph on a timer.
 draft={...accepted};hint(reason);render();requestSnapshot(true);
}
backend()?.addEventListener?.("arMixBuiltinSonKuQueue",r=>{
 if(!pending||r?.requestId!==pending.requestId)return;
 if(r.status==="REJECTED")finishFailure("DSP REJECTED · "+(r.errorCode||"STALE"));
});
backend()?.addEventListener?.("arMixBuiltinSonKuAck",r=>{
 if(!pending||r?.requestId!==pending.requestId)return;
 if(r.status!=="APPLIED")return finishFailure("DSP NOT APPLIED · "+(r.errorCode||"STALE"));
 pending.ack=true;
 hint(pending.timedOut?"DSP TIMEOUT · VERIFYING READBACK":"DSP APPLIED · VERIFYING READBACK");
 requestSnapshot(true);
});
function acceptSettingsReadback(incoming,appliedRequestId,c){
 // A scheduled keyboard/slider edit owns draft just like a held pointer.
 const ownsDraft=liveTimer!==null||latest!==null||drag||dialDrag||rangeEdits.size!==0;
 if(pending){
  // Strict native contract even after timeout: matching ACK, THEN a
  // subsequent snapshot of the same graph/device/insert and request.
  const sent=pending.context;
  if(!pending.ack||appliedRequestId!==pending.requestId||
     sent.channelId!==c.channelId||sent.instanceId!==c.instanceId||
     String(sent.deviceEpoch)!==String(c.deviceEpoch)||
     String(sent.graphRevision)!==String(c.graphRevision)||
     sent.workspaceToken!==c.workspaceToken)return false;
  const recovered=pending.timedOut,transport=pending.holdOrbitPhase;
  accepted={...incoming};pending=null;
  if(recovered||transport||!ownsDraft)draft={...incoming};
  if(transport){visualPhase=angle(incoming.startAzimuthDegrees);observedAt=0;visualAt=0;}
  hint("DSP APPLIED · ACCEPTED");
  if(!recovered)flushLatest();
 }else{
  // Advance accepted even while a throttled gesture owns the display.
  accepted={...incoming};
  if(!ownsDraft)draft={...incoming};
 }
 return true;
}
backend()?.addEventListener?.("arMixBuiltinSonKuSnapshot",r=>{
 if(r?.requestId!==readId||!current)return;
 const c=context();if(!c||r.status!=="ACCEPTED"||
   r.channelId!==c.channelId||r.instanceId!==c.instanceId||
   String(r.deviceEpoch)!==String(c.deviceEpoch)||
   String(r.graphRevision)!==String(c.graphRevision))return;
 const measured=(r.schemaVersion===3 || r.schemaVersion===4 ||
   r.schemaVersion===5 || r.schemaVersion===6 || r.schemaVersion===7 || r.schemaVersion===8 || r.schemaVersion===9 || r.schemaVersion===10 || r.schemaVersion===11 || r.schemaVersion===12) &&
   Number.isFinite(r.settings?.directElevationDegrees);
 if(r.schemaVersion!==2&&!measured)return;
 const incoming=normalizeSettings(r.settings);
 if(!measured)delete incoming.directElevationDegrees;
 if(!valid(incoming))return;
 // Activation happens only after a fully identity-bound native readback.
 xyzCapable=measured;
 p83Capable=r.schemaVersion===4 && r.p83SpeakerModes===true &&
   Number.isInteger(incoming.renderMode) &&
   typeof incoming.musicCompatibleLowFrequency==="boolean" &&
   Number.isFinite(incoming.headYawDegrees);
 p90Capable=(r.schemaVersion===11||r.schemaVersion===12) && r.p90TrueExternalSpeaker===true &&
    Number.isFinite(incoming.hrtfElevationTrimDegrees);
 // Separate from schema v11: old P9.0 DSP must not receive the P9.1/9.2 label.
 p91p92Capable=p90Capable && r.p91p92MusicBassFoundation===true;
 // Independent of schema version: only this exact measured native DSP
 // can claim the *experimental* depth calibration, not P9.1 baseline.
 p94Capable=p91p92Capable && r.p94FrontBackDepthCue===true;
 p95Capable=p91p92Capable && r.p95MusicalPresence===true;
 p96Capable=p95Capable && r.p96DistanceReinforcement===true;
 p97Capable=p96Capable && r.p97StageImpact===true;
 p98Capable=p97Capable && r.schemaVersion===12 &&
   r.p98SceneVoicing===true && Number.isInteger(incoming.sceneVoicing) &&
   incoming.sceneVoicing>=0 && incoming.sceneVoicing<=3;
 // Schema v12 remains unchanged. Truthfully require the native DSP flag.
 p99Capable=p98Capable && r.p99MusicalVocalDepth===true;
 p89Capable=(r.schemaVersion===10||p90Capable) && r.p89StereoRoomDepth===true &&
    Number.isFinite(incoming.hrtfElevationTrimDegrees);
  p88Capable=(r.schemaVersion===9||p89Capable) && r.p88PerceptualAlignment===true &&
   Number.isFinite(incoming.hrtfElevationTrimDegrees);
 p87Capable=(r.schemaVersion===8||p88Capable) && r.p87MusicalAirBody===true;
 p86Capable=(r.schemaVersion===7 || p87Capable) && r.p86HorizontalFocus===true;
 p85Capable=(r.schemaVersion===6 || p86Capable) && r.p85AcousticCoherence===true;
 p84Capable=(r.schemaVersion===5 || p85Capable) && r.p84MusicFusion===true &&
   Number.isInteger(incoming.renderMode) &&
   (incoming.renderMode===0||incoming.renderMode===3||
    (p85Capable&&incoming.renderMode===4)||
    (p86Capable&&incoming.renderMode===5)||
    (p87Capable&&incoming.renderMode===6)||
    (p88Capable&&incoming.renderMode===7)||
     (p89Capable&&incoming.renderMode===8)||
     (p90Capable&&incoming.renderMode===9)) &&
   typeof incoming.musicCompatibleLowFrequency==="boolean" &&
   incoming.musicCompatibleLowFrequency===false &&
   Number.isFinite(incoming.headYawDegrees);
 if(!p88Capable)delete incoming.hrtfElevationTrimDegrees;
 if(!(p83Capable||p84Capable)){
  delete incoming.renderMode;
  delete incoming.musicCompatibleLowFrequency;
  delete incoming.headYawDegrees;
 }
 musicSafeStereo=measured && r.musicSafeStereo===true;
 p8TransparentBass=musicSafeStereo && r.p8TransparentBass===true;
 p82MultibandRoom=p8TransparentBass && r.p82MultibandRoom===true;
 const receiptAt=performance.now(),logicalKey=logicalSnapshotKey(c);
 if(window.ArSonMixPerf?.active)window.ArSonMixPerf.sample("sonku.snapshotRttMs",Math.max(0,receiptAt-readSentAt));
 readId="";readSentAt=0;
 if(!acceptSettingsReadback(incoming,r.appliedRequestId,c))return;
 const firstLogicalRead=Boolean(logicalKey)&&!logicalReadKey;
 if(logicalKey){logicalReadKey=logicalKey;logicalReadAt=receiptAt;}
 else {logicalReadKey="";logicalReadAt=-Infinity;}
 if(Number.isFinite(r.observedAzimuthDegrees) && root.dataset.fxState==="on"){
  // Disabled PCM has no running phase: never oscillate around stale native
  // readbacks or repeatedly restart a non-existent bypassed audio orbit.
  if(logicalKey){
   // Offline readback is a saved scene, not a running callback clock.
   // Preserve the visual preview, without dragging it back every refresh.
   if(firstLogicalRead)visualPhase=angle(r.observedAzimuthDegrees);
   observedAt=0;
  }else{
   if(!observedAt)visualPhase=angle(r.observedAzimuthDegrees);
   observed=r.observedAzimuthDegrees;observedAt=receiptAt;
  }
 }
 syncPower();
 if(controlKey()!==lastControlKey)render();
 else {if(!canAnimate())drawSpeakers();syncVisualFrame();}
});
let windowGesture=null,windowParked=false;
const clamp=(v,min,max)=>Math.max(min,Math.min(max,v));
// Match GEQ31's partial off-screen parking; only retain a recoverable grip.
// A newly opened responsive preview still fits, and native inline clipping
// remains owned by the existing native workspace controller.
function placeWindow(x,y,parked=windowParked){
 const r=root.getBoundingClientRect(),h=root.querySelector(".sk-head").getBoundingClientRect();
 const gripX=Math.min(130,r.width,innerWidth),gripY=Math.min(24,h.height,innerHeight);
 root.style.left=clamp(x,parked?Math.min(0,gripX-r.width):0,Math.max(0,innerWidth-(parked?gripX:r.width)))+"px";
 root.style.top=clamp(y,parked?Math.min(0,gripY-h.height):0,Math.max(0,innerHeight-(parked?gripY:r.height)))+"px";
 root.style.transform="none";
}
function constrainWindow(){
 if(root.hidden||window.__ARMIX_NATIVE_INLINE_FX_CLIP__)return;
 const r=root.getBoundingClientRect();
 if(!r.width||!r.height)return;
 placeWindow(r.left,r.top);
}
const head=root.querySelector(".sk-head");
head.addEventListener("pointerdown",e=>{
 if(e.button!==0||e.target.closest("button,select,input,a"))return;
 const r=root.getBoundingClientRect();
 windowGesture={id:e.pointerId,dx:e.clientX-r.left,dy:e.clientY-r.top};
 head.setPointerCapture(e.pointerId);e.preventDefault();
});
head.addEventListener("pointermove",e=>{
 if(!windowGesture||windowGesture.id!==e.pointerId)return;
 windowParked=true;
 placeWindow(e.clientX-windowGesture.dx,e.clientY-windowGesture.dy);
 e.preventDefault();
});
const stopWindowDrag=e=>{
 if(!windowGesture||e.pointerId!==windowGesture.id)return;
 windowGesture=null;
 if(head.hasPointerCapture?.(e.pointerId))head.releasePointerCapture(e.pointerId);
};
head.addEventListener("pointerup",stopWindowDrag);
head.addEventListener("pointercancel",stopWindowDrag);
head.addEventListener("lostpointercapture",stopWindowDrag);
head.addEventListener("dblclick",e=>{
 if(e.target.closest("button,select,input,a"))return;
 if(window.__ARMIX_NATIVE_INLINE_FX_CLIP__)return;
 const r=root.getBoundingClientRect();
 windowParked=false;placeWindow((innerWidth-r.width)/2,(innerHeight-r.height)/2);
 e.preventDefault();
});
window.addEventListener("resize",constrainWindow);
$("sizeSwitch").addEventListener("click",e=>{
 const b=e.target.closest("[data-size-mode]");if(!b)return;
 root.dataset.size=b.dataset.sizeMode;
 for(const key of $("sizeSwitch").querySelectorAll("[data-size-mode]"))key.setAttribute("aria-pressed",String(key.dataset.sizeMode===root.dataset.size));
 constrainWindow();
});
$("skPower").addEventListener("click",()=>{
 if(!current || $("skPower").disabled)return;
 if(native()){
  window.__ARMIX_NATIVE_M2__?.consumeAction?.(
   current.track,"slotPower",{dataset:{slot:String(current.slot)}});
 }else{
  current.track.slotBypass??=[];
  current.track.slotBypass[current.slot]=!current.track.slotBypass[current.slot];
  syncPower();syncVisualFrame();
 }
});
// Preserve focus, LED and dropdown appearance through an ordinary Orbit
// transaction. Block conflicting real gestures before any target handler
// can edit draft. Tab navigation, Close, Power and window chrome remain usable.
// Timeout still uses the existing inert/disabled recovery presentation.
for(const type of ["pointerdown","pointermove","pointerup","click","dblclick","keydown","keyup","wheel","input"]){
 root.addEventListener(type,e=>{
  if(!pending?.holdOrbitPhase||!e.target.closest?.(".sk-stage,.sk-controls,#skPreset"))return;
  if((type==="keydown"||type==="keyup")&&e.key==="Tab")return;
  if(e.cancelable)e.preventDefault();
  e.stopImmediatePropagation();
 },{capture:true,passive:false});
}
$("skPreset").addEventListener("change",()=>{
 const picker=$("skPreset");
 const preset=factoryPresets[picker.value];
 if(!presetAvailable(draft)||!preset||pending?.holdOrbitPhase||drag||dialDrag||rangeEdits.size||
    (picker.value==="orbitStage"&&!p99Capable)){
  render();return;
 }
 const scene=fitElevation({...draft,...preset,renderMode:9,
  musicCompatibleLowFrequency:false});
 // P9.7/v11 native MUST NOT accept speculative v12 voicing fields.
 // Venue's acoustic numbers and stage ID=0 are identical to the checkpoint.
 if(!p98Capable)delete scene.sceneVoicing;
 // Cancel a deferred scalar before queuing a complete scene. The existing
 // single-in-flight ACK/readback queue remains the only native SET owner.
 if(!commitInput(scene))render();
});
$("skClose").addEventListener("click",()=>{stopOrbitCompositor();root.hidden=true;current=null;xyzCapable=false;p85Capable=false;p86Capable=false;p87Capable=false;p88Capable=false;p89Capable=false;p90Capable=false;p91p92Capable=false;p94Capable=false;p95Capable=false;p96Capable=false;p97Capable=false;p98Capable=false;p99Capable=false;musicSafeStereo=false;p8TransparentBass=false;p82MultibandRoom=false;
 cancelLiveTimer();pending=null;latest=null;readId="";readSentAt=0;dialDrag=null;
 drag=null;windowGesture=null;rangeEdits.clear();gestureStart.clear();lastLiveAt=0;
 if(clock!==null){clearInterval(clock);clock=null;}
 if(frame!==null){cancelAnimationFrame(frame);frame=null;}});

$("skUpgrade").addEventListener("click",()=>{
 if(!p90Capable||draft.renderMode===9||pending||!context())return;
 const scene={...draft,renderMode:9,musicCompatibleLowFrequency:false};
 const legacy=draft.renderMode===0 && draft.spacePreset===0 &&
   draft.startAzimuthDegrees===0 && draft.moving===true &&
   Math.abs(draft.stereoSpreadDegrees-60)<.001 &&
   Math.abs(draft.outputTrim-.75)<.001 &&
   Math.abs(draft.roomAmount-.55)<.001 && Math.abs(draft.ambience-.30)<.001 &&
   Math.abs(draft.sourceDistanceMeters-1.6)<.001;
 if(legacy)Object.assign(scene,{moving:false,stereoSpreadDegrees:82,
   outputTrim:1,spacePreset:3,sourceDistanceMeters:1.6,roomAmount:.78,ambience:.33});
 if(!send(scene))render();
});
$("skMotion").addEventListener("click",()=>send({...draft,moving:!draft.moving},false,true));
$("skDirection").addEventListener("click",()=>send({...draft,clockwise:!draft.clockwise}));
root.querySelectorAll("[data-sk-room]").forEach(btn=>btn.addEventListener("click",()=>{
 const preset=Number(btn.dataset.skRoom),max=roomMaxDistance[preset];
 const proposed={...draft,spacePreset:preset,
  sourceDistanceMeters:preset===0?draft.sourceDistanceMeters:
   Math.min(draft.sourceDistanceMeters,max)};
 const fitted=xyzCapable?fitElevation(proposed):proposed;
 if(send(fitted)&&xyzCapable &&
    fitted.directElevationDegrees!==proposed.directElevationDegrees)
  hint("ELEVATION FITTED TO ROOM · AWAITING DSP ACK");
}));
for(const [id,key,convert] of [
 ["skDistance","sourceDistanceMeters",v=>v],
 ["skElevation","directElevationDegrees",v=>v],
 ["skHrtfAlign","hrtfElevationTrimDegrees",v=>v],
 ["skReflections","roomAmount",v=>v/100],
 ["skAmbience","ambience",v=>v/100]]) {
 const slider=$(id);
 // ALL acoustic sliders stream PCM changes on input, not only on release.
 // Thumb ownership survives stale ACK snapshots; no speculative "APPLIED".
 slider.addEventListener("pointerdown",()=>{
  rangeEdits.add(id);gestureStart.set(id,draft[key]);
 });
 slider.addEventListener("input",()=>{
  if(slider.disabled)return;
  const value=Number(slider.value);
  if(!Number.isFinite(value))return;
  rangeEdits.add(id);
  const proposed={...draft,[key]:convert(value)};
  const fitted=key==="sourceDistanceMeters"&&xyzCapable
   ?fitElevation(proposed):proposed;
  liveInput(fitted);
 });
 slider.addEventListener("change",()=>{
  gestureStart.delete(id);rangeEdits.delete(id);
  if(slider.disabled)return;
  const value=Number(slider.value);
  if(Number.isFinite(value))commitInput({...draft,[key]:convert(value)});
 });
 slider.addEventListener("pointercancel",()=>{
  const original=gestureStart.has(id)?gestureStart.get(id):accepted[key];
  gestureStart.delete(id);rangeEdits.delete(id);
  commitInput({...draft,[key]:original});
 });
}
for(const [id,key,convert] of [
 ["skSpeed","revolutionSeconds",v=>v],
 ["skSpread","stereoSpreadDegrees",v=>v],
 ["skHeadYaw","headYawDegrees",v=>v],
 ["skTrim","outputTrim",v=>fromDb(v)]]) {
 const input=$(id);
 input.addEventListener("input",()=>{if(input.disabled)return;const v=Number(input.value);
  if(Number.isFinite(v))liveInput({...draft,[key]:convert(v)});
 });
 input.addEventListener("change",()=>{
  if(input.disabled)return;
  const value=Number(input.value);
  if(Number.isFinite(value))commitInput({...draft,[key]:convert(value)});
 });
}
// Tactile dials use the SAME bounded live gesture publisher as acoustic
// sliders. Keyboard, mouse and touch all have one native PCM authority.
for(const [id,initial] of [["skSpeed",12],["skSpread",60],["skHeadYaw",0],["skTrim",0]]){
 const input=$(id),dial=input.closest(".sk-dial");
 const min=Number(input.min),max=Number(input.max),step=Number(input.step)||1;
 dial.addEventListener("pointerdown",e=>{
  if(e.button!==0||input.disabled)return;
  e.preventDefault();input.focus({preventScroll:true});
  dialDrag={id,pointer:e.pointerId,startY:e.clientY,origin:Number(input.value),moved:false};
  dial.setPointerCapture(e.pointerId);
 });
 dial.addEventListener("pointermove",e=>{
  if(!dialDrag||dialDrag.id!==id||dialDrag.pointer!==e.pointerId)return;
  const delta=dialDrag.startY-e.clientY;
  if(Math.abs(delta)>2)dialDrag.moved=true;
  if(!dialDrag.moved)return;
  const raw=dialDrag.origin+delta*(max-min)/135*(e.shiftKey?.1:1);
  const bounded=Math.min(max,Math.max(min,raw));
  const next=Math.min(max,Math.max(min,min+Math.round((bounded-min)/step)*step));
  if(Number(input.value)!==next){input.value=String(next);input.dispatchEvent(new Event("input",{bubbles:true}));}
 });
 const finish=e=>{
  if(!dialDrag||dialDrag.id!==id||dialDrag.pointer!==e.pointerId)return;
  const moved=dialDrag.moved;
  dialDrag=null;
  if(dial.hasPointerCapture(e.pointerId))dial.releasePointerCapture(e.pointerId);
  if(moved)input.dispatchEvent(new Event("change",{bubbles:true}));
 };
 dial.addEventListener("pointerup",finish);
 dial.addEventListener("pointercancel",e=>{
  if(dialDrag?.id!==id || dialDrag.pointer!==e.pointerId)return;
  input.value=String(dialDrag.origin);dialDrag=null;
  input.dispatchEvent(new Event("input",{bubbles:true}));
  input.dispatchEvent(new Event("change",{bubbles:true}));
 });
 dial.addEventListener("dblclick",e=>{
  if(input.disabled)return;
  e.preventDefault();input.value=String(initial);
  input.dispatchEvent(new Event("input",{bubbles:true}));
  input.dispatchEvent(new Event("change",{bubbles:true}));
 });
}
for(const input of root.querySelectorAll('input[type="range"]'))
 window.ArMixFxGesture.bindRange(input,{target:input.closest(".sk-dial")||input,enabled:()=>!!current&&(!native()||!!context())});
const map=$("skMap");
function toAzimuth(e) {
 const r=map.getBoundingClientRect(),g=sceneGeometry;
 if(!r.width||!r.height)return null;
 const x=(e.clientX-r.left)/r.width*g.w,y=(e.clientY-r.top)/r.height*g.h;
 return angle(Math.atan2((x-g.cx)/g.rx,-(y-g.cy)/g.ry)*180/Math.PI);
}
const signed=v=>((v+540)%360)-180;
map.addEventListener("pointerdown",e=>{
 const node=e.target.closest(".sk-src");if(!node||e.button!==0)return;
 const az=toAzimuth(e);if(az===null)return;
 if(draft.moving&&compositorOrbit){
  const phase=compositorPhase(compositorOrbit);
  if(phase!==null)visualPhase=phase;
 }
 const source=Number(node.dataset.index),phase=draft.moving?visualPhase:draft.startAzimuthDegrees,yaw=draft.headYawDegrees??0;
 node.focus({preventScroll:true});
 drag={source,pointer:e.pointerId,starting:{...draft},moved:false,presetValue:$("skPreset").value,
   offset:signed(angle(phase-yaw+(source?1:-1)*draft.stereoSpreadDegrees/2)-az)};
 syncVisualFrame();map.setPointerCapture?.(e.pointerId);e.preventDefault();
});
map.addEventListener("pointermove",e=>{
 if(!drag||drag.pointer!==e.pointerId)return;
 const az=toAzimuth(e);if(az===null)return;
 const value=signed(angle(az+drag.offset+(draft.headYawDegrees??0)-(drag.source?1:-1)*draft.stereoSpreadDegrees/2));
 drag.moved=true;liveInput({...draft,startAzimuthDegrees:value,moving:false});
});
map.addEventListener("pointerup",e=>{
 if(!drag||drag.pointer!==e.pointerId)return;
 const moved=drag.moved;drag=null;
 if(map.hasPointerCapture?.(e.pointerId))map.releasePointerCapture(e.pointerId);
 if(moved)commitInput({...draft});else renderPresetPicker(draft);syncVisualFrame();
});
function cancelSourceDrag(e){
 if(!drag||drag.pointer!==e.pointerId)return;
 const prior=drag.starting,moved=drag.moved;drag=null;
 if(moved)commitInput(prior);else renderPresetPicker(draft);syncVisualFrame();
}
map.addEventListener("pointercancel",cancelSourceDrag);
map.addEventListener("lostpointercapture",cancelSourceDrag);
map.addEventListener("keydown",e=>{
 if(!e.target.closest(".sk-src")||!["ArrowLeft","ArrowRight","ArrowUp","ArrowDown"].includes(e.key))return;
 e.preventDefault();
 if(draft.moving&&compositorOrbit){
  const phase=compositorPhase(compositorOrbit);
  if(phase!==null)visualPhase=phase;
 }
 const phase=draft.moving?visualPhase:draft.startAzimuthDegrees;
 const delta=(e.key==="ArrowRight"||e.key==="ArrowUp"?1:-1)*(e.shiftKey?10:1);
 send({...draft,startAzimuthDegrees:signed(angle(phase+delta)),moving:false});
});
const api={
 id:ID,
 insert(target){return Boolean(window.__ARMIX_NATIVE_M2__?.insertPlugin?.(ID,target));},
 open(track,slot){
  // The state-only editor is preserved for an accepted offline workspace.
  // No failed live JUCE open may fall back to WebView.
  const s=snapshot(),id=window.__ARMIX_NATIVE_M2__?.nativeIdFor?.(track);
  const fx=s?.graph?.channels?.find(x=>x.id===id)?.inserts?.[slot];
  const offline=s?.logical===true&&s.admitted===false&&s.retained===false&&
   typeof s.workspaceToken==="string"&&s.workspaceToken.length>0;
  if(native()&&offline&&(!id||!Number.isInteger(slot)||slot<0||slot>=8||
     fx?.catalogId!==ID||typeof fx.id!=="string"||!fx.id))return false;
  const data=window.__JUCE__?.initialisationData;
  if(native()&&!offline&&(data?data.arMixSonKuRenderer?.[0]!=="WEBVIEW2_AB":
     window.__ARMIX_NATIVE_M2__?.sonkuNativeRequired?.()===true))return false;
  stopOrbitCompositor();
  cancelLiveTimer();pending=null;latest=null;readId="";readSentAt=0;dialDrag=null;
  observedAt=0;visualAt=0;visualPhase=0;lastLiveAt=0;
  lastSpeakerPhase=lastSpeakerSpread=lastSpeakerYaw=null;lastAzAt=lastMetadataAt=-Infinity;previousAz="";lastControlKey=null;
  logicalReadKey="";logicalReadAt=-Infinity;
  drag=null;rangeEdits.clear();gestureStart.clear();
  accepted=defaults();draft=defaults();xyzCapable=false;
  p83Capable=p84Capable=p85Capable=p86Capable=p87Capable=p88Capable=
   p89Capable=p90Capable=p91p92Capable=p94Capable=p95Capable=p96Capable=p97Capable=p98Capable=p99Capable=false;
  musicSafeStereo=p8TransparentBass=p82MultibandRoom=false;
  current={track,slot,instanceId:null};
  if(native()&&(s?.admitted||s?.logical)&&fx?.catalogId===ID)current.instanceId=fx.id;
  $("skChannel").textContent=String(track.name)+" · FX "+(slot+1);
  root.dataset.fxTrackId=String(track.id);root.dataset.fxSlot=String(slot);
  root.hidden=false;
  windowParked=false;constrainWindow();syncPower();
  hint(native()?"READING ACCEPTED DSP":"BROWSER VISUAL ONLY · NO AUDIO");
  if(native())requestSnapshot();
  if(clock!==null)clearInterval(clock);
  clock=setInterval(()=>{if(root.hidden)return;
    syncPower();syncVisualFrame();serviceNativeTransaction();},250);
  if(frame!==null){cancelAnimationFrame(frame);frame=null;}
  render();
 },
 close(){$("skClose").click();}
};
window.ArSonMixNativeSonKu=Object.freeze(api);
})();
