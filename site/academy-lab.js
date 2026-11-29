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
    }else if(mode==="gate" || mode==="ducker"){
      const xf=n=>linear(n,-60,0,x0,x1),yf=n=>linear(n,-210,0,y1,y0);
      const fn=mode==="gate"?n=>n<v.threshold?v.threshold+(n-v.threshold)*v.ratio:n:n=>-12-(n>=v.threshold?v.depth:0);
      chart([-60,-45,-30,-15,0].map(n=>[n,String(n)]),[-200,-150,-100,-50,0],"Input / key dBFS","dBFS",xf,yf);
      const n=mode==="gate"?v.input:v.key;
      pts=mode==="gate"?[[-60,fn(-60)],[v.threshold,fn(v.threshold)],[0,fn(0)]]:[[-60,-12],[v.threshold,-12],[v.threshold,fn(v.threshold)],[0,fn(0)]];
      pts=pts.map(([x,y])=>[xf(x),yf(y)]);ref=[[xf(-60),yf(mode==="gate"?-60:-12)],[xf(0),yf(mode==="gate"?0:-12)]];
      p=[xf(n),yf(fn(n))];put("out",fn(n),"dBFS");put("gr",(mode==="gate"?n:-12)-fn(n),"dB");
    }else if(mode==="reverb"){
      const xf=n=>linear(n,0,4,x0,x1),yf=n=>linear(n,-90,0,y1,y0),fn=t=>Math.max(-90,-60*t/v.rt);
      chart([0,1,2,3,4].map(n=>[n,String(n)]),[-90,-60,-30,0],"s","dB",xf,yf);
      pts=Array.from({length:81},(_,i)=>[xf(i/20),yf(fn(i/20))]);ref=[[x0,yf(-60)],[x1,yf(-60)]];p=[xf(v.time),yf(fn(v.time))];put("level",fn(v.time),"dB");put("rt",v.rt,"s");
    }else if(mode==="delay"){
      const period=60/v.bpm,xf=n=>linear(n,0,4,x0,x1),yf=n=>linear(n,-90,0,y1,y0),f=v.feedback/100;
      chart([0,1,2,3,4].map(n=>[n,String(n)]),[-90,-60,-30,0],"s","dB",xf,yf);
      for(let n=1;n*period<=4;n++){let x=xf(n*period),y=yf(Math.max(-90,n===1?0:20*(n-1)*Math.log10(Math.max(f,.0000001))));pts.push([x,y1],[x,y],[x,y1])}
      ref=[[x0,y1],[x1,y1]];p=[xf(period),yf(0)];put("ms",period*1000,"ms");put("repeat",Math.max(-90,20*Math.log10(Math.max(f,.0000001))),"dB");
    }else if(mode==="pan"){
      const xf=n=>linear(n,-100,100,x0,x1),yf=n=>linear(n,0,100,y1,y0),left=n=>100*Math.cos((n+100)*Math.PI/400)**2;
      chart([[-100,"L"],[0,"C"],[100,"R"]],[0,25,50,75,100],"","%",xf,yf);
      pts=Array.from({length:101},(_,i)=>[xf(i*2-100),yf(left(i*2-100))]);ref=Array.from({length:101},(_,i)=>[xf(i*2-100),yf(100-left(i*2-100))]);p=[xf(v.pan),yf(left(v.pan))];put("left",left(v.pan),"%");put("right",100-left(v.pan),"%");
    }else if(mode==="sum"){
      const xf=n=>linear(n,0,180,x0,x1),yf=n=>linear(n,-90,0,y1,y0),fn=n=>Math.max(-90,-12+20*Math.log10(Math.max(2*Math.cos(n*Math.PI/360),1e-7)));
      chart([0,45,90,135,180].map(n=>[n,String(n)]),[-90,-60,-30,0],"°","dBFS",xf,yf);pts=Array.from({length:181},(_,i)=>[xf(i),yf(fn(i))]);ref=[[x0,yf(-12)],[x1,yf(-12)]];p=[xf(v.phase),yf(fn(v.phase))];put("out",fn(v.phase),"dBFS");
    }else if(mode==="latency"){
      const xf=n=>linear(n,0,1024,x0,x1),yf=n=>linear(n,0,32,y1,y0),fn=n=>1000*n/v.rate;
      chart([0,256,512,768,1024].map(n=>[n,String(n)]),[0,8,16,24,32],"samples","ms",xf,yf);pts=[[xf(0),yf(0)],[xf(1024),yf(fn(1024))]];ref=[[xf(0),yf(0)],[xf(1024),yf(1024*1000/48000)]];p=[xf(v.samples),yf(fn(v.samples))];put("ms",fn(v.samples),"ms");
    }else if(mode==="send"){
      const xf=n=>linear(n,-36,6,x0,x1),yf=n=>linear(n,-90,0,y1,y0),pre=-18+v.send;
      chart([-36,-24,-12,0,6].map(n=>[n,String(n)]),[-90,-60,-30,0],"fader dB","dBFS",xf,yf);pts=[[xf(-36),yf(pre-36)],[xf(6),yf(pre+6)]];ref=[[x0,yf(pre)],[x1,yf(pre)]];p=[xf(v.fader),yf(pre+v.fader)];put("pre",pre,"dBFS");put("post",pre+v.fader,"dBFS");
    }else return;
    curve.setAttribute("d",path(pts));reference.setAttribute("d",path(ref));point.setAttribute("cx",p[0]);point.setAttribute("cy",p[1]);
  }
  for(const input of inputs)input.addEventListener("input",render);
  lab.querySelector(".lab-reset").addEventListener("click",()=>{for(const e of inputs)e.value=e.defaultValue;render()});
  render();box.hidden=false;
})();
