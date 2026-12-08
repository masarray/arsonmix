// SPDX-License-Identifier: AGPL-3.0-only
import test from "node:test";
import assert from "node:assert/strict";
import {readFileSync,mkdtempSync,writeFileSync,rmSync} from "node:fs";
import {tmpdir} from "node:os";
import {join} from "node:path";
import {fileURLToPath} from "node:url";
import {execFileSync} from "node:child_process";
test("FORGE V6.6 actual C++ optical model converges, retargets and wraps monotonically",()=>{
 const tmp=mkdtempSync(join(tmpdir(),"forge66-"));
 try {
  const source=join(tmp,"test.cpp"),exe=join(tmp,"test");
  const header=fileURLToPath(new URL("../engine/builtin_fx/GuitarRigForge66Motion.h",import.meta.url)).replaceAll("\\","/");
  writeFileSync(source,`#include "${header}"
#include <cassert>
using namespace armix::builtin_fx::forge66;
int main(){
 OpticalTransition t;t.reset(0);assert(!t.active(1));assert(t.retarget(1,100));
 assert(t.value(100)==0&&t.value(240)==1&&!t.active(240));
 for(unsigned i=101;i<=240;++i)assert(t.value(i)>=t.value(i-1)&&t.value(i)<=1);
 float mid=t.value(150);assert(t.retarget(.38f,150));assert(t.value(150)==mid);
 assert(t.value(290)==.38f&&!t.active(290));assert(!t.retarget(.38f,300));
 t.reset(0);t.retarget(1,0xfffffff0u);assert(t.active(8));assert(t.value(150)==1);
 assert(targetStrength(false,true,false)==0);assert(targetStrength(false,false,true)==0);
 for(unsigned f=0;f<4;++f){unsigned count=0;for(unsigned i=0;i<4;++i)count+=selectedDevice(i,f);assert(count==1);}
 assert(navX(0)==25.f&&navX(6)==1111.f);
 assert(detent(.505,.5,true,false)==.5&&detent(.52,.5,true,false)==.52);
 assert(detent(.505,.5,true,true)==.505&&detent(.505,.5,false,false)==.505);
 assert(endpointLevel(10,true,true)==10&&endpointLevel(20,true,true)==16);
 assert(endpointLevel(10,false,true)==0&&endpointLevel(10,true,false)==0);
}`);
  execFileSync("c++",["-std=c++17","-O2",source,"-o",exe],{stdio:"pipe"});execFileSync(exe,[],{stdio:"pipe"});
 }finally{rmSync(tmp,{recursive:true,force:true});}
});
test("FORGE V6.6 native ownership and real endpoint guards",()=>{
 const e=readFileSync(new URL("../engine/builtin_fx/GuitarRigEditor.h",import.meta.url),"utf8");
 assert(e.includes("if(!active)opticalTimer_.stopTimer();"));
 assert(e.includes("if(changed&&!opticalTimer_.isTimerRunning())opticalTimer_.startTimerHz(60)"));
 assert(e.includes("opticsReady_=false;opticalTimer_.stopTimer();"));
 assert(e.includes("opticalPaint_[i]=next;if(usesPrecisionChrome())repaint(scaled82(forge82::chain(i)))"));assert(e.includes("else repaint(scaled({78.f+210.f*float(i),666,184,148}))"));
 assert(e.includes("forge66::endpointLevel(in,live,wet)"));
 assert(e.includes("hostOverlay_==HostOverlay::none"));
 assert(e.includes("forge66::detent(v,getDoubleClickReturnValue()"));
 for(const f of ["well","reflection","rail","enabled","link"]){
  const svg=readFileSync(new URL("../design-references/guitar-fx/interaction-v66/"+f+".svg",import.meta.url),"utf8");
  assert(svg.startsWith("<svg ")&&svg.includes("viewBox=")&&svg.includes("</svg>"));
  assert(!/<image|<script|https?:\/\/(?!www\.w3\.org\/2000\/svg)/.test(svg));
 }
});
