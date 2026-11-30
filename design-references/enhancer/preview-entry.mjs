/* SPDX-License-Identifier: AGPL-3.0-only */
import {mountEnhancer} from "./editor.mjs";
const manifest=await fetch("./presets.json").then(r=>{if(!r.ok)throw Error("manifest unavailable");return r.json();});
const identity={instanceId:"design-preview",epoch:"1"};let revision=0;
const initial={params:{...manifest.presets.find(p=>p.id==="signature").params,enabled:true},revision:"0",identity};
const editor=mountEnhancer({scope:document,manifest,initial,transport:{native:false,
 send:(m,receive,later)=>{later(()=>receive({identity,requestId:m.requestId,ok:true,revision:String(++revision),params:m.params}),16);return true;}},
 onClose:()=>{document.querySelector(".unit").hidden=true;document.getElementById("closed-preview").hidden=false;document.getElementById("reopen").focus();}});
document.getElementById("reopen").addEventListener("click",()=>location.reload(),{once:true});
window.addEventListener("pagehide",editor.dispose,{once:true});
