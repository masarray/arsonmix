// SPDX-License-Identifier: AGPL-3.0-only
// Fast, browser-independent regression of the approved floating workspaces.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';

const read=path=>readFileSync(new URL('../'+path,import.meta.url),'utf8');
const code=read('site/preview-v2/assets/mixer-contextual-buttons.js');
const css=read('site/preview-v2/assets/mixer-contextual-buttons.css');
const start=code.indexOf('/* ArSonMiX shared floating-window movement.');
assert.ok(start>=0,'one modeless pointer controller required');
const controller=code.slice(start,code.indexOf('/* Built-in FX wheel gestures are owned',start));

test('All approved modeless tool windows share one drag source',()=>{
  for(const id of ['#pluginBrowser','#channelIdentity','#fastPicker','#wireConfigWindow','#wireWorkspace','#routeChoice',
    '.armix-audio-dialog','#arIOOverlay .arIOWindow','#arSendEditor',
    '.arSourceChooser','#arRoutingLabPanel','#nativeFxSelector .native-dialog',
    '#nativePluginManager .native-dialog','#nativeMySounds .native-dialog',
    '#nativeOrbit .native-dialog','#armixMidiManagerHost'])
    assert.ok(controller.includes("'"+id+"'"),'missing floating contract for '+id);
  assert.match(controller,/event\.button!==0\|\|event\.isPrimary===false/);
  assert.match(controller,/event\.target\.closest\?\.\(blocked\)/);
  assert.match(controller,/handle\.setPointerCapture/);
  assert.match(controller,/window\.addEventListener\('pointercancel'/);
  assert.match(controller,/window\.addEventListener\('resize'/);
  assert.doesNotMatch(controller,/send\(|emitEvent\(|routingGraph|AudioContext|setInterval/);
});

test('Pointer drag clips at viewport edges, retains title grip and releases capture',()=>{
  const listeners=new Map(),windowEvents=new Map(),data=new Map();
  let width=700,height=500,rect={left:30,top:40,width:300,height:180};
  let captured=false,released=false,prevented=false;
  const handle={
    contains:target=>target.kind==='header',
    getBoundingClientRect:()=>({...rect,height:32}),
    setPointerCapture:()=>{captured=true;},
    hasPointerCapture:()=>captured,
    releasePointerCapture:()=>{released=true;captured=false;}
  };
  const style={setProperty:(k,v)=>data.set(k,v)};
  const panel={
    hidden:false,style,offsetWidth:300,offsetHeight:180,
    querySelector:()=>handle,
    matches:()=>true,
    closest:()=>null,
    getClientRects:()=>[{}],
    getBoundingClientRect:()=>({...rect}),
    classList:{add:c=>data.set('class',c),contains:c=>data.get('class')===c}
  };
  const target={
    kind:'header',
    closest:q=>q.startsWith('button,')?null:panel
  };
  const document={
    documentElement:{get clientWidth(){return width;},get clientHeight(){return height;}},
    addEventListener:(name,fn)=>listeners.set(name,fn),
    querySelectorAll:()=>[panel]
  };
  const window={innerWidth:width,innerHeight:height,
    addEventListener:(name,fn)=>windowEvents.set(name,fn)};
  vm.runInNewContext(controller,{document,window,console});
  const down=listeners.get('pointerdown');
  down({button:0,isPrimary:true,pointerId:7,clientX:60,clientY:65,
    target,preventDefault:()=>{prevented=true;}});
  assert.equal(prevented,true);
  assert.equal(captured,true);
  assert.equal(data.get('position'),'fixed');
  assert.equal(data.get('left'),'30px');
  assert.equal(data.get('top'),'40px');
  windowEvents.get('pointermove')({pointerId:7,clientX:1000,clientY:900});
  assert.equal(data.get('left'),'570px'); // 130px title remains
  assert.equal(data.get('top'),'476px'); // 24px title remains
  windowEvents.get('pointermove')({pointerId:7,clientX:-100,clientY:-100});
  assert.equal(data.get('left'),'-130px');
  assert.equal(data.get('top'),'-8px');
  windowEvents.get('pointerup')({pointerId:7});
  assert.equal(released,true);
  windowEvents.get('pointermove')({pointerId:7,clientX:0,clientY:0});
  assert.equal(data.get('left'),'-130px','no drag after release');
  const control={kind:'button',closest:q=>q.startsWith('button,')?{}:panel};
  down({button:0,isPrimary:true,pointerId:8,clientX:75,clientY:70,
    target:control,preventDefault:()=>{throw Error('button hijacked');}});
  assert.equal(captured,false);
  width=330;height=250;rect={left:570,top:476,width:300,height:180};
  windowEvents.get('resize')();
  assert.equal(data.get('left'),'258px');
  assert.equal(data.get('top'),'226px');
  rect={left:258,top:226,width:300,height:180};
  listeners.get('dblclick')({target,preventDefault(){}});
  assert.equal(data.get('left'),'15px');
  assert.equal(data.get('top'),'35px');
  down({button:0,isPrimary:true,pointerId:9,clientX:270,clientY:235,
    target,preventDefault(){}});
  windowEvents.get('lostpointercapture')({pointerId:9});
  const left=data.get('left');
  windowEvents.get('pointermove')({pointerId:9,clientX:20,clientY:20});
  assert.equal(data.get('left'),left,'capture loss stops drag');
});

test('Floating closes share one token family; Plugin Manager actions have one local owner',()=>{
  for(const id of ['#identityClose','#pluginClose','#fastClose',
    '#wireConfigClose','#wireWsClose','#routeChoiceClose','#playerClose',
    '[data-audio-close]','[data-io-close]','[data-send-close]',
    '[data-source-close]','.armix-floating-close','.armix-builtin-fx-close'])
    assert.ok(css.includes(id),'close surface missing: '+id);
  assert.ok(css.includes('#fastManage'),'quick picker action missing');
  const pluginCss=read('site/preview-v2/assets/mixer-plugin-browser.css');
  for(const action of ['#pluginImport','#pluginScan','#pluginAddPath'])
    assert.ok(!css.includes(action),'Plugin Manager action leaked into contextual owner: '+action);
  assert.match(pluginCss,/\.plugin-footer button,\.scan-add button\{background:#203c4b;/);
  assert.match(pluginCss,/\.plugin-footer button:hover:not\(:disabled\),\.scan-add button:hover:not\(:disabled\)/);
  assert.match(pluginCss,/min-height:28px/);
  assert.match(css,/--armix-floating-action-bg:/);
  assert.match(css,/--armix-floating-close-face:/);
  assert.match(css,/min-height:28px!important/);
  assert.match(css,/cursor:grab;touch-action:none;user-select:none/);
});

test('SoundPad and unavailable FX use the same SVG Close as native captions',()=>{
  const native=read('src/ArSonFloatingCloseButton.h');
  const path=native.match(/svgPath="([^"]+)"/)?.[1];
  assert.ok(path&&css.includes(path),'SVG path must be identical');
  const pad=read('site/preview-v2/assets/soundpad.js');
  const frame=read('scripts/build_approved_native_gui.py');
  assert.match(pad,/data-op="close" class="armix-floating-close" aria-label="Close SoundPad"><\/button>/);
  assert.match(frame,/id="fxWindowAbort" class="armix-floating-close"/);
  assert.match(frame,/#fxWindowBody #fxWindowAbort\[hidden\]\{display:none!important\}/);
  assert.match(css,/radial-gradient\(circle closest-side,#a2dce9d0,#a2dce900\)/);
  assert.match(native,/0xd0a2dce9u/);
});

test('P0-C shared FX workspace raises existing nodes, bounds z-order and closes only active',()=>{
 const marker='/* FX RACK workstation recovery';
 const source=code.slice(code.indexOf(marker));
 const handlers={},winHandlers={},panels=new Map(),closed=[];
 const roots=['mxNativeComp','mxNativeGeq31','mxNativePeq'];
 for(const id of roots){
  const panel={id,hidden:false,dataset:{},style:{zIndex:'0'},
    getClientRects:()=>[{}],matches:()=>true,closest:()=>null,querySelectorAll:()=>[]};
  panels.set('#'+id,panel);
 }
 const document={querySelector:s=>panels.get(s)||null,querySelectorAll:()=>[],
   getElementById:id=>panels.get('#'+id),
   addEventListener:(type,fn)=>handlers[type]=fn};
 const window={addEventListener:(type,fn)=>winHandlers[type]=fn};
 for(const [key,id] of [['ArSonMixNativeCompressor',roots[0]],['ArSonMixGraphicEq31',roots[1]],['ArSonMixNativeEq',roots[2]]])
   window[key]={close(){closed.push(id);panels.get('#'+id).hidden=true;}};
 vm.runInNewContext(source,{window,document,getComputedStyle:el=>({visibility:'visible',zIndex:el.style.zIndex})});
 const ws=window.ArSonMixFxWorkspace;
 const c=panels.get('#'+roots[0]),g=panels.get('#'+roots[1]),e=panels.get('#'+roots[2]);
 assert.ok(ws.raise(g));assert.ok(ws.raise(c));
 assert.equal(ws.activeEditor(),c);
 const pointer=panel=>handlers.pointerdown({isTrusted:true,button:0,isPrimary:true,target:{closest:()=>panel}});
 const focus=panel=>handlers.focusin({isTrusted:true,target:{closest:()=>panel}});
 for(let i=0;i<1000;i++){pointer(g);focus(c);}
 assert.equal(ws.activeEditor(),c);
 assert.equal(c.style.zIndex,'9002');
 assert.ok(Number(c.style.zIndex)>Number(g.style.zIndex));
 let consumed=0;
 winHandlers.keydown({key:'Escape',preventDefault(){consumed++},stopImmediatePropagation(){consumed++}});
 assert.deepEqual(closed,[roots[0]]);assert.equal(consumed,2);
 assert.equal(ws.activeEditor(),g);
 assert.ok(!g.hidden&&!e.hidden);
});

test('MIDI remount uses persisted full containment and releases observation',()=>{
  let width=800,height=540,x=180,y=40,w=608,h=480;
  const data=new Map(),storage=new Map(),listeners=new Map(),winEvents=new Map();
  const style={setProperty(k,v){data.set(k,v);if(k==='left')x=parseFloat(v);if(k==='top')y=parseFloat(v);}};
  const rect=()=>({left:x,top:y,width:w,height:h});
  const handle={getBoundingClientRect:()=>({...rect(),height:34}),contains:()=>true};
  const panel={id:'armixMidiManagerHost',style,hidden:false,matches:s=>s==='#armixMidiManagerHost',
    closest:()=>null,querySelector:()=>handle,getClientRects:()=>[{}],getBoundingClientRect:rect,
    classList:{add(){},contains(){return true;}}};
  let observed=0,unobserved=0;
  class ResizeObserver{observe(){observed++;}unobserve(){unobserved++;}}
  const document={documentElement:{get clientWidth(){return width;},get clientHeight(){return height;}},
    addEventListener:(n,f)=>listeners.set(n,f),querySelectorAll:()=>[panel]};
  const window={localStorage:{getItem:k=>storage.get(k)??null,setItem:(k,v)=>storage.set(k,v)},
    addEventListener:(n,f)=>winEvents.set(n,f)};
  vm.runInNewContext(controller,{document,window,ResizeObserver});
  const api=window.ArSonMixFloatingWindows;
  api.attach(panel);assert.equal(observed,1);assert.equal(x,180);assert.equal(y,40);
  const target={closest:q=>q.startsWith('button,')?null:q==='#armixMidiManagerHost'?panel:null};
  listeners.get('pointerdown')({button:0,isPrimary:true,pointerId:1,clientX:200,clientY:50,target,preventDefault(){}});
  winEvents.get('pointermove')({pointerId:1,clientX:-500,clientY:999});
  assert.equal(x,8);assert.equal(y,52);winEvents.get('pointerup')({pointerId:1});
  assert.equal(JSON.parse(storage.get('armix.midi.manager.position.v1')).left,8);
  api.detach(panel);assert.equal(unobserved,1);
  x=180;y=40;api.attach(panel);assert.equal(x,8);assert.equal(y,52);
  width=640;height=400;h=370;winEvents.get('resize')();
  assert.equal(x,8);assert.equal(y,22);api.detach(panel);assert.equal(unobserved,2);
});
