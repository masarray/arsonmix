"use strict";
// Pure mathematical learning models; no Web Audio, IPC, network or native DSP.
(() => {
  const lab=document.querySelector("[data-lab]");if(!lab)return;
  const mode=lab.dataset.lab, id=document.documentElement.lang==="id";
  const inputs=[...lab.querySelectorAll("input[data-param]")], box=lab.querySelector(".lab-interactive");
  const svg=lab.querySelector("svg"), grid=svg.querySelector(".lab-grid"), labels=svg.querySelector(".lab-labels");
  const curve=svg.querySelector(".lab-curve"), reference=svg.querySelector(".lab-reference"), point=svg.querySelector(".lab-point");
  const ns="http://www.w3.org/2000/svg", x0=43,x1=348,y0=12,y1=158;
  const format=(v,unit="dB") => (Math.abs(v)<0.00001?0:Math.round(v*10)/10).toLocaleString(id?"id-ID":"en-US",{maximumFractionDigits:1,useGrouping:false})+(unit===":1"?":1":unit?" "+unit:"");
  const put=(name,v,unit)=>{lab.querySelector('[data-reading="'+name+'"]').textContent=format(v,unit)};
  function element(parent,tag,attrs,text){const e=document.createElementNS(ns,tag);for(const [k,v] of Object.entries(attrs))e.setAttribute(k,v);if(text!==undefined)e.textContent=text;parent.append(e);return e}
  function chart(xs,ys,xLabel,yLabel,xf,yf){
    grid.replaceChildren();labels.replaceChildren();
    for(const [v,label] of xs){const x=xf(v);element(grid,"path",{d:"M"+x+" "+y0+"V"+y1});element(labels,"text",{x,y:173,"text-anchor":"middle"},label)}
    for(const v of ys){const y=yf(v);element(grid,"path",{d:"M"+x0+" "+y+"H"+x1});element(labels,"text",{x:x0-6,y:y+3,"text-anchor":"end"},String(v))}
    element(labels,"text",{x:x1,y:185,"text-anchor":"end"},xLabel);
    element(labels,"text",{x:4,y:9},yLabel);
  }
  const path=pts=>pts.map(([x,y],i)=>(i?"L":"M")+x.toFixed(2)+" "+y.toFixed(2)).join(" ");
  const linear=(v,lo,hi,start,end)=>start+(v-lo)/(hi-lo)*(end-start);
  // RBJ digital peaking biquad magnitude, fs=48000. Display only, not product DSP.
  function bell(f,center,gain,q){
    const A=Math.pow(10,gain/40),w0=2*Math.PI*center/48000,alpha=Math.sin(w0)/(2*q),c=-2*Math.cos(w0);
    const w=2*Math.PI*f/48000,cr=Math.cos(w),ci=-Math.sin(w),c2=Math.cos(2*w),s2=-Math.sin(2*w);
    const n0=1+alpha*A,n2=1-alpha*A,d0=1+alpha/A,d2=1-alpha/A;
    return 10*Math.log10(((n0+c*cr+n2*c2)**2+(c*ci+n2*s2)**2)/((d0+c*cr+d2*c2)**2+(c*ci+d2*s2)**2));
  }
  function render(){
    const v=Object.fromEntries(inputs.map(e=>[e.dataset.param,Number(e.value)]));
    for(const e of inputs)e.closest("label").querySelector("output").textContent=format(Number(e.value),e.dataset.unit);
    const status=lab.querySelector(".lab-status");status.textContent="";lab.dataset.over="false";
    let pts=[],ref=[],p;
    if(mode==="gain"){
      const values=[v.input,v.input+v.gain,v.input+v.gain+v.fader],xf=n=>linear(n,0,2,x0+20,x1-20),yf=n=>linear(n,-110,40,y1,y0);
      chart([[0,id?"Sumber":"Source"],[1,"GAIN"],[2,"FADER"]],[-100,-75,-50,-25,0,25],"","dBFS",xf,yf);
      pts=values.map((n,i)=>[xf(i),yf(n)]);ref=[[x0,yf(0)],[x1,yf(0)]];p=pts[2];
      put("stage",values[1],"dBFS");put("out",values[2],"dBFS");put("margin",-values[2],"dB");
      const over=values[1]>0||values[2]>0;lab.dataset.over=String(over);
      status.textContent=over?(id?"Ada tahap di atas 0 dBFS; periksa batas hardware dan output.":"A stage exceeds 0 dBFS; check hardware and output limits."):(id?"Tidak ada tahap di atas 0 dBFS pada model ini.":"No stage exceeds 0 dBFS in this model.");
    }else if(mode==="compressor"){
      const xf=n=>linear(n,-60,0,x0,x1),yf=n=>linear(n,-60,0,y1,y0),comp=n=>n<=v.threshold?n:v.threshold+(n-v.threshold)/v.ratio;
      chart([-60,-45,-30,-15,0].map(n=>[n,String(n)]),[-60,-45,-30,-15,0],id?"Input dBFS":"Input dBFS","dBFS",xf,yf);
      pts=[[-60,comp(-60)],[v.threshold,v.threshold],[0,comp(0)]].map(([x,y])=>[xf(x),yf(y)]);ref=[[xf(-60),yf(-60)],[xf(0),yf(0)]];p=[xf(v.input),yf(comp(v.input))];
      put("out",comp(v.input),"dBFS");put("gr",v.input-comp(v.input),"dB");
    }else if(mode==="eq"){
      const xf=f=>linear(Math.log10(f),Math.log10(20),Math.log10(20000),x0,x1),yf=n=>linear(n,-12,12,y1,y0);
      chart([[20,"20"],[100,"100"],[1000,"1k"],[10000,"10k"],[20000,"20k"]],[-12,-6,0,6,12],"Hz","dB",xf,yf);
      for(let i=0;i<=160;i++){const f=20*Math.pow(1000,i/160);pts.push([xf(f),yf(bell(f,v.freq,v.gain,v.q))])}
      ref=[[x0,yf(0)],[x1,yf(0)]];p=[xf(v.freq),yf(v.gain)];
      put("center",bell(v.freq,v.freq,v.gain,v.q),"dB");put("octave",bell(v.freq*2,v.freq,v.gain,v.q),"dB");
    }else return;
    curve.setAttribute("d",path(pts));reference.setAttribute("d",path(ref));point.setAttribute("cx",p[0]);point.setAttribute("cy",p[1]);
  }
  for(const input of inputs)input.addEventListener("input",render);
  lab.querySelector(".lab-reset").addEventListener("click",()=>{for(const e of inputs)e.value=e.defaultValue;render()});
  render();box.hidden=false;
})();
