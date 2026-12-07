"""One additive native Parametric EQ injection into approved /preview/ assembler.
No alternate GUI, pseudo FX row, fixed pre-VST DSP bank or demo audio engine.
An accepted EQ uses the same rack slot, ChannelId, and FX control as VST3.
"""
CATALOG="armix.builtin.channel-eq.v1"
DUCKER_SCRIPT='<script defer src="assets/mixer-native-ducker.js?v=ducker-1"></script>'
GESTURE_SCRIPT='<script defer src="assets/mixer-builtin-fx-gesture.js?v=1"></script>'
SCRIPT='<script defer src="assets/mixer-native-peq.js?v=eq-graph2-fx-recovery"></script>'
COMP_SCRIPT='<script defer src="assets/mixer-native-compressor.js?v=comp-2-fx-recovery"></script>'
HARMONY_SCRIPT='<script defer src="assets/mixer-native-harmony.js?v=harmony2-fx-recovery"></script>'
THROW_SCRIPT='<script defer src="assets/mixer-native-vocal-throw.js?v=throw-2-fx-recovery"></script>'
SONKU_SCRIPT='<script defer src="assets/mixer-native-sonku.js?v=sonku-2-fx-recovery"></script>'
GEQ_SCRIPT='<script defer src="assets/mixer-native-geq31.js?v=geq-v14h-centered-output"></script>'
PRESET_SCRIPT='<script defer src="assets/mixer-builtin-fx-preset-bar.js?v=preset-shared-m4"></script>'
DEZ_SCRIPT='<script defer src="assets/mixer-native-de-ezzer.js?v=dez-native-v1"></script>'
DEZ_HOST_SCRIPT='<script defer src="assets/mixer-native-de-ezzer-host.js?v=dez-native-v1"></script>'

PICKER_HEAD="function renderFastPicker(){"
PICKER_FN="""function insertChosenNativeGeq(){
 const t=tracks.concat(master).find(x=>x.id===activeFxTarget?.channelId);
 const slot=Number(activeFxTarget?.slot);
 if(!t||!Number.isInteger(slot)||slot<0||slot>=8){
  say('Graphic EQ 31 · choose an empty FX insert');return false;
 }
 if(window.__JUCE__?.backend?.emitEvent){
  const host=window.ArSonMixGraphicEq31;
  if(!host?.insert){say('Graphic EQ 31 WebView editor unavailable');return false;}
  return host.insert(activeFxTarget);
 }
 if(t.fx[slot]!=='None'){say('FX insert occupied');return false;}
 t.fx[slot]='Graphic EQ 31';t.slotBypass[slot]=false;
 t.fxInsertIds[slot]={id:'visual-geq-'+t.id+'-'+slot,name:'Graphic EQ 31'};
 refreshStrip(t);setFastPicker(false);
 say('Graphic EQ 31 · BROWSER PREVIEW ONLY · no audio DSP');
 return true;
}
function insertChosenNativeEq(){
 const t=tracks.concat(master).find(x=>x.id===activeFxTarget?.channelId);
 const slot=Number(activeFxTarget?.slot);
 if(!t||!Number.isInteger(slot)||slot<0||slot>=8){
   say('Parametric EQ · choose an empty FX insert');return false;
 }
 if(window.__JUCE__?.backend?.emitEvent){
   const host=window.ArSonMixNativeEq;
   if(!host?.insert){
     say('Native FX host not ready · audio unchanged');return false;
   }
   host.insert(activeFxTarget);
   // The existing native ACK + subsequent accepted snapshot will replace the
   // empty slot. Do not optimistically draw an ACTIVE effect or open editor.
   return true;
 }
 if(t.fx[slot]!=='None'){
   say('FX slot already occupied · choose an empty insert');return false;
 }
 t.fx[slot]='Parametric EQ';t.slotBypass[slot]=false;
 t.fxInsertIds[slot]={id:'visual-eq-'+t.id+'-'+slot,name:'Parametric EQ'};
 refreshStrip(t);setFastPicker(false);
 say('Parametric EQ · browser visual preview ONLY · no audio DSP');
 return true;
}
function insertChosenNativeCompressor(){
 const t=tracks.concat(master).find(x=>x.id===activeFxTarget?.channelId);
 const slot=Number(activeFxTarget?.slot);
 if(!t||!Number.isInteger(slot)||slot<0||slot>=8){
  say('Compressor · choose an empty FX insert');return false;
 }
 if(window.__JUCE__?.backend?.emitEvent){
  const host=window.ArSonMixNativeCompressor;
  if(!host?.insert){say('Native Compressor host unavailable');return false;}
  host.insert(activeFxTarget);return true;
 }
 if(t.fx[slot]!=='None'){
  say('FX slot already occupied · choose an empty insert');return false;
 }
 t.fx[slot]='Compressor';t.slotBypass[slot]=false;
 t.fxInsertIds[slot]={id:'visual-comp-'+t.id+'-'+slot,name:'Compressor'};
 refreshStrip(t);setFastPicker(false);
 say('Compressor · browser preview ONLY · no audio DSP');return true;
}
function insertChosenNativeHarmony(){
 const t=tracks.concat(master).find(x=>x.id===activeFxTarget?.channelId);
 const slot=Number(activeFxTarget?.slot);
 if(!t||!Number.isInteger(slot)||slot<0||slot>=8){
   say('Harmonice · choose an empty FX insert');return false;
 }
 if(window.__JUCE__?.backend?.emitEvent){
   if(!window.ArSonMixNativeHarmony?.insert){
     say('Native Harmony host not ready · audio unchanged');return false;
   }
   window.ArSonMixNativeHarmony.insert(activeFxTarget);
   return true;
 }
 if(t.fx[slot]!=='None'){
   say('FX slot already occupied');return false;
 }
 t.fx[slot]='Harmonice';t.slotBypass[slot]=false;
 t.fxInsertIds[slot]={id:'visual-harmony-'+t.id+'-'+slot,name:'Harmonice'};
 refreshStrip(t);setFastPicker(false);
 say('Harmonice · browser preview ONLY · no DSP');
 return true;
}
function insertChosenNativeThrow(){
 const t=tracks.concat(master).find(x=>x.id===activeFxTarget?.channelId);
 const slot=Number(activeFxTarget?.slot);
 if(!t||!Number.isInteger(slot)||slot<0||slot>=8){
  say('Vocal Throw · choose an empty FX insert');return false;
 }
 if(window.__JUCE__?.backend?.emitEvent){
  const host=window.ArSonMixNativeVocalThrow;
  if(!host?.insert){say('Native Vocal Throw host unavailable');return false;}
  host.insert(activeFxTarget);return true;
 }
 if(t.fx[slot]!=='None'){
  say('FX slot already occupied · choose an empty insert');return false;
 }
 t.fx[slot]='Vocal Throw';t.slotBypass[slot]=false;
 t.fxInsertIds[slot]={id:'visual-throw-'+t.id+'-'+slot,name:'Vocal Throw',catalogId:'armix.builtin.vocal-throw.v1'};
 refreshStrip(t);setFastPicker(false);
 say('Vocal Throw · browser preview ONLY · no audio DSP');return true;
}
function insertChosenNativeSonKu(){
 const t=tracks.concat(master).find(x=>x.id===activeFxTarget?.channelId);
 const slot=Number(activeFxTarget?.slot);
 if(!t||!Number.isInteger(slot)||slot<0||slot>=8){
  say('8D-SonKu · choose an empty FX insert');return false;
 }
 if(window.__JUCE__?.backend?.emitEvent){
  if(!window.ArSonMixNativeSonKu?.insert){
   say('8D-SonKu native FX host unavailable');return false;
  }
  return window.ArSonMixNativeSonKu.insert(activeFxTarget);
 }
 if(t.fx[slot]!=='None'){
  say('FX slot already occupied');return false;
 }
 t.fx[slot]='8D-SonKu';t.slotBypass[slot]=false;
 t.fxInsertIds[slot]={id:'visual-sonku-'+t.id+'-'+slot,name:'8D-SonKu'};
 refreshStrip(t);setFastPicker(false);
 say('8D-SonKu · browser visual preview ONLY · no audio');return true;
}
function renderFastPicker(){"""
PICKER_RENDER="plugEl('fastResults').innerHTML=list.length?list.map(p=>"
PICKER_RENDER_NEW="""const eqBuiltin=!q||['parametric eq','peq','channel eq','built-in fx'].some(n=>n.includes(q))?
 '<button class="fast-effect" type="button" data-fast-native-eq="1"><span class="fast-effect-title">Parametric EQ</span><span class="fast-effect-kind">Native · 8-band · ordered insert</span></button>':'';
 const geqBuiltin=!q||['graphic eq 31','graphic equalizer','geq31','31-band','eq','built-in fx'].some(n=>n.includes(q))?
 '<button class="fast-effect" type="button" data-fast-native-geq="1"><span class="fast-effect-title">Graphic EQ 31</span><span class="fast-effect-kind">Native · 31-band · 1/3 octave</span></button>':'';
 const compBuiltin=!q||['compressor','comp','dynamics','built-in fx'].some(n=>n.includes(q))?
 '<button class="fast-effect" type="button" data-fast-native-comp="1"><span class="fast-effect-title">Compressor</span><span class="fast-effect-kind">Native · 0-sample added latency · dynamics</span></button>':'';
 const harmonyBuiltin=!q||['harmonice','arson harmony','harmony','vocal harmony','built-in fx'].some(n=>n.includes(q))?
 '<button class="fast-effect" type="button" data-fast-native-harmony="1"><span class="fast-effect-title">Harmonice</span><span class="fast-effect-kind">Native · 3–5 voices · live pitch</span></button>':'';
 const throwBuiltin=!q||['vocal delay','vocal throw','throw','delay','echo','phrase','concert','built-in fx'].some(n=>n.includes(q))?
 '<button class="fast-effect" type="button" data-fast-native-throw="1"><span class="fast-effect-title">Vocal Throw</span><span class="fast-effect-kind">Native · phrase-aware concert echo</span></button>':'';
 const sonkuBuiltin=!q||['8d-sonku','sonku','8d','binaural','spatial','orbit','built-in fx'].some(n=>n.includes(q))?
 '<button class="fast-effect" type="button" data-fast-native-sonku="1"><span class="fast-effect-title">8D-SonKu</span><span class="fast-effect-kind">Native · measured HRTF · 360° spatial orbit</span></button>':'';
 // One catalog-driven builtin shelf. Keep the dedicated SonKu editor button
 // exactly once: it is excluded from generic native catalog items, as are
 // EQ/Comp/Harmony/Throw which already have specialized editor actions.
 const specializedIds=new Set([
  'armix.builtin.channel-eq.v1',
  'armix.builtin.graphic-eq31.v1',
  'armix.builtin.channel-compressor.v1',
  'armix.builtin.arson-harmony.v1',
  'armix.builtin.vocal-throw.v1',
  'armix.builtin.8d-sonku.v1'
 ]);
 const nativeExtra=list.filter(p=>p.format==='Native' &&
   p.id.startsWith('armix.builtin.')&&!specializedIds.has(p.id)).map(p=>
  '<button class="fast-effect" type="button" data-fast-id="'+escapeHtml(p.id)+'"><span class="fast-effect-title">'+escapeHtml(p.name)+'</span><span class="fast-effect-kind">Native · '+escapeHtml(p.category)+'</span></button>'
 ).join('');
 const builtin=(eqBuiltin||geqBuiltin||compBuiltin||harmonyBuiltin||throwBuiltin||sonkuBuiltin||nativeExtra?
  '<div class="fast-fx-category">BUILT-IN FX</div>':'')+
  nativeExtra+eqBuiltin+geqBuiltin+compBuiltin+harmonyBuiltin+throwBuiltin+sonkuBuiltin;
 // Native processors must not appear twice or under the VST3 PLUGINS heading.
 const vstItems=list.filter(p=>p.format!=='Native');
 plugEl('fastResults').innerHTML=builtin+'<div class="fast-fx-category">VST3 PLUGINS</div>'+(vstItems.length?vstItems.map(p=>"""
PICKER_END=""").join(''):'<div class="fast-empty">No matching effects</div>';"""
PICKER_END_NEW=""").join(''):'<div class="fast-empty">No matching effects</div>');"""
PICKER_CLICK=" const btn=e.target.closest('[data-fast-id]');if(btn)insertCatalogPlugin(btn.dataset.fastId);"
PICKER_CLICK_NEW=""" if(e.target.closest('[data-fast-native-geq]')){insertChosenNativeGeq();return;}
 if(e.target.closest('[data-fast-native-harmony]')){insertChosenNativeHarmony();return;}
 if(e.target.closest('[data-fast-native-eq]')){insertChosenNativeEq();return;}
 if(e.target.closest('[data-fast-native-comp]')){insertChosenNativeCompressor();return;}
 if(e.target.closest('[data-fast-native-throw]')){insertChosenNativeThrow();return;}
 if(e.target.closest('[data-fast-native-sonku]')){insertChosenNativeSonKu();return;}
 const btn=e.target.closest('[data-fast-id]');if(btn)insertCatalogPlugin(btn.dataset.fastId);"""
PICKER_ENTER="if(b){e.preventDefault();insertCatalogPlugin(b.dataset.fastId);}"
PICKER_ENTER_NEW="if(b){e.preventDefault();if(b.hasAttribute('data-fast-native-harmony'))insertChosenNativeHarmony();else if(b.hasAttribute('data-fast-native-throw'))insertChosenNativeThrow();else if(b.hasAttribute('data-fast-native-eq'))insertChosenNativeEq();else if(b.hasAttribute('data-fast-native-geq'))insertChosenNativeGeq();else if(b.hasAttribute('data-fast-native-comp'))insertChosenNativeCompressor();else if(b.hasAttribute('data-fast-native-sonku'))insertChosenNativeSonKu();else insertCatalogPlugin(b.dataset.fastId);}"
OPEN=" if(a==='openPlugin'){openFastPicker(t,Number(btn.dataset.slot),btn);return;}"
OPEN_NEW=""" if(a==='openPlugin'){
  const index=Number(btn.dataset.slot);
  if(t.fx[index]==='Parametric EQ'){
   if(!window.ArSonMixFxWorkspace?.focusInsert(t.id,index,'mxNativePeq',t.fxInsertIds?.[index]?.id)){
    window.ArSonMixNativeEq?.open(t,index);
    window.ArSonMixFxWorkspace?.openedPreview(document.getElementById('mxNativePeq'),t.fxInsertIds?.[index]?.id);
   }
   return;
  }
  if(t.fx[index]==='Graphic EQ 31'){
   if(!window.ArSonMixFxWorkspace?.focusInsert(t.id,index,'mxNativeGeq31',t.fxInsertIds?.[index]?.id)){
    window.ArSonMixGraphicEq31?.open(t,index);
    window.ArSonMixFxWorkspace?.openedPreview(document.getElementById('mxNativeGeq31'),t.fxInsertIds?.[index]?.id);
   }
   return;
  }
  if(t.fx[index]==='Auto Ducker'){
   if(!window.ArSonMixFxWorkspace?.focusInsert(t.id,index,'mxNativeDucker',t.fxInsertIds?.[index]?.id)){
    window.ArSonMixNativeDucker?.open(t,index);
    window.ArSonMixFxWorkspace?.openedPreview(document.getElementById('mxNativeDucker'),t.fxInsertIds?.[index]?.id);
   }
   return;
  }
  if(t.fx[index]==='Compressor'){
   if(!window.ArSonMixFxWorkspace?.focusInsert(t.id,index,'mxNativeComp',t.fxInsertIds?.[index]?.id)){
    window.ArSonMixNativeCompressor?.open(t,index);
    window.ArSonMixFxWorkspace?.openedPreview(document.getElementById('mxNativeComp'),t.fxInsertIds?.[index]?.id);
   }
   return;
  }
  if(t.fx[index]==='Harmonice'||t.fx[index]==='ArSon Harmony'){
   if(!window.ArSonMixFxWorkspace?.focusInsert(t.id,index,'mxNativeHarmony',t.fxInsertIds?.[index]?.id)){
    window.ArSonMixNativeHarmony?.open(t,index);
    window.ArSonMixFxWorkspace?.openedPreview(document.getElementById('mxNativeHarmony'),t.fxInsertIds?.[index]?.id);
   }
   return;
  }
  const insertCatalogId=t.fxInsertIds?.[index]?.catalogId;
  if(insertCatalogId==='armix.builtin.vocal-throw.v1'||
    (!insertCatalogId&&['Vocal Throw','Vocal Delay','ArSon Vocal Throw'].includes(t.fx[index]))){
   if(!window.ArSonMixFxWorkspace?.focusInsert(t.id,index,'mxNativeVocalThrow',t.fxInsertIds?.[index]?.id)){
    window.ArSonMixNativeVocalThrow?.open(t,index);
    window.ArSonMixFxWorkspace?.openedPreview(document.getElementById('mxNativeVocalThrow'),t.fxInsertIds?.[index]?.id);
   }
   return;
  }
  if(t.fx[index]==='8D-SonKu'){
   if(!window.ArSonMixFxWorkspace?.focusInsert(t.id,index,'mxNativeSonKu',t.fxInsertIds?.[index]?.id)){
    window.ArSonMixNativeSonKu?.open(t,index);
    window.ArSonMixFxWorkspace?.openedPreview(document.getElementById('mxNativeSonKu'),t.fxInsertIds?.[index]?.id);
   }
   return;
  }
  openFastPicker(t,index,btn);return;
 }"""
def apply_native_peq(html: str)->str:
    anchors=((PICKER_HEAD,PICKER_FN),
             (PICKER_RENDER,PICKER_RENDER_NEW),
             (PICKER_END,PICKER_END_NEW),
             (PICKER_CLICK,PICKER_CLICK_NEW),
             (PICKER_ENTER,PICKER_ENTER_NEW),
             (OPEN,OPEN_NEW))
    if html.count('</head>')!=1 or html.count('</body>')!=1 or \
       SCRIPT in html or COMP_SCRIPT in html or DUCKER_SCRIPT in html or GESTURE_SCRIPT in html or HARMONY_SCRIPT in html or THROW_SCRIPT in html or PRESET_SCRIPT in html or SONKU_SCRIPT in html or GEQ_SCRIPT in html or 'insertChosenNativeEq' in html:
        raise ValueError("Parametric EQ requires one pristine approved compiled GUI")
    for before,after in anchors:
        if html.count(before)!=1:
            raise ValueError('Ambiguous approved picker/editor anchor: '+before[:90])
        html=html.replace(before,after,1)
    html=html.replace('</body>',GESTURE_SCRIPT+'\n'+PRESET_SCRIPT+'\n'+SCRIPT+'\n'+COMP_SCRIPT+'\n'+DUCKER_SCRIPT+'\n'+HARMONY_SCRIPT+'\n'+THROW_SCRIPT+'\n'+SONKU_SCRIPT+'\n'+GEQ_SCRIPT+'\n'+DEZ_SCRIPT+'\n'+DEZ_HOST_SCRIPT+'\n</body>',1)
    return html
