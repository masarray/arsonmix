// SPDX-License-Identifier: AGPL-3.0-only
const assert=require("node:assert/strict"),vm=require("../site/preview-v2/assets/midi-view-model.js");
const initial=vm.empty();
const raw={sequence:"1",revision:"1",context:"1",session:"1",phase:"idle",target:"",message:"",devices:[{id:"1",label:"Device",connected:true,enabled:true}],targets:[{id:"9223372036854775809",label:"Vocal / Fader",admitted:true}],mappings:[{id:"1",device:"1",target:"9223372036854775809",hardware:"CC 7",label:"Vocal / Fader",mode:"Pickup",status:"Active"}]};
const m=vm.accept(initial,raw);
assert.notEqual(m,initial);assert.equal(m.targets[0].id,"9223372036854775809");
assert.equal(vm.accept(m,raw),m);
assert.equal(vm.accept(m,{...raw,sequence:"2",revision:"0"}),m);
assert.equal(vm.accept(m,{...raw,sequence:"2",targets:[...raw.targets,...raw.targets]}),m);
assert.equal(vm.accept(m,{...raw,sequence:"2",mappings:[{...raw.mappings[0],mode:"bogus"}]}),m);
assert.equal(vm.command(m,"2","learn",{target:"9223372036854775809"}).expectedContextEpoch,"1");
assert.equal(vm.command(m,"2","learn",{target:"123"}),null);
assert.equal(vm.command({...m,phase:"pending"},"2","cancel"),null);
assert.equal(vm.command({...m,devices:[{...m.devices[0],enabled:false}]},"2","learn",{target:m.targets[0].id}),null);
assert.equal(vm.filter(m,"vocal").length,1);assert.equal(vm.filter(m,"music").length,0);
assert.equal(vm.filter(m,"","2").length,0);
console.log("MIDI ViewModel contracts PASS");
