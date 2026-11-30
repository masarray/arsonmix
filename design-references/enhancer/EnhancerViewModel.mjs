/* SPDX-License-Identifier: AGPL-3.0-only */
// Presentation-only, no native defaults, no DSP. Inject host transport and
// scheduler so teardown and final-value delivery are testable without DOM.
export function createEnhancerViewModel({initial,send,changed,schedule, cancel}){
 let accepted=Object.freeze({...initial.params}), revision=BigInt(initial.revision);
 let draft=null,flight=null,timer=null,disposed=false,serial=0,error=null,final=false;
 const identity=Object.freeze({...initial.identity});
 const snapshot=()=>Object.freeze({accepted,draft,display:Object.freeze({...accepted,...flight?.params,...draft}),revision:String(revision),pending:!!flight,error});
 const publish=()=>{if(!disposed)changed(snapshot());};
 const stopTimer=()=>{if(timer!==null){cancel(timer);timer=null;}};
 function pump(){
  if(disposed||flight||!draft)return;
  stopTimer();const params=draft;draft=null;final=false;
  const requestId=String(++serial);flight={requestId,params};
  try{if(send({identity,requestId,baseRevision:String(revision),params})!==true){flight=null;error="queue rejected";}}
  catch{flight=null;error="transport unavailable";}
  publish();
 }
 function queue(){
  if(disposed||flight||!draft)return;
  if(final){pump();return;}
  if(timer===null)timer=schedule(()=>{timer=null;pump();},34);
 }
 function edit(patch,commit=false){
  if(disposed)return false;
  draft=Object.freeze({...accepted,...flight?.params,...draft,...patch});
  error=null;final=final||commit;queue();publish();return true;
 }
 function receive(message){
  if(disposed||!flight||message.requestId!==flight.requestId||
     Object.keys(identity).some(k=>message.identity?.[k]!==identity[k]))return false;
  if(message.ok===true){
   let next;try{next=BigInt(message.revision);}catch{return false;}
   if(next<=revision||!message.params)return false;
   accepted=Object.freeze({...message.params});revision=next;error=null;
  }else error=message.error||"native rejected";
  flight=null;queue();publish();return true;
 }
 function dispose(){if(disposed)return;disposed=true;stopTimer();flight=null;draft=null;}
 return Object.freeze({edit,receive,dispose,snapshot});
}
