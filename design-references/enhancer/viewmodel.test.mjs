// SPDX-License-Identifier: AGPL-3.0-only
import assert from "node:assert/strict";
import {createEnhancerViewModel} from "./EnhancerViewModel.mjs";
let pending=new Map(), serial=0, writes=[], updates=0;
const identity={instanceId:"9007199254740993",epoch:"12"};
const vm=createEnhancerViewModel({initial:{params:{amount:.65,bass:.55},revision:"1",identity},send:m=>{writes.push(m);return true;},changed:()=>updates++,schedule:f=>{pending.set(++serial,f);return serial;},cancel:id=>pending.delete(id)});
for(let i=0;i<100;i++)vm.edit({amount:i/100});
assert.equal(pending.size,1);assert.equal(writes.length,0);
vm.edit({amount:1},true);assert.equal(pending.size,0);assert.equal(writes.length,1);
assert.equal(vm.snapshot().accepted.amount,.65);assert.equal(vm.snapshot().display.amount,1);
vm.edit({bass:.9},true);assert.equal(writes.length,1);
assert.equal(vm.receive({identity:{...identity,epoch:"13"},requestId:"1",ok:true,revision:"2",params:{amount:1}}),false);
assert.equal(vm.receive({identity,requestId:"1",ok:true,revision:"2",params:{amount:1,bass:.55}}),true);
assert.equal(writes.length,2);assert.equal(writes[1].params.bass,.9);
assert.equal(vm.receive({identity,requestId:"2",ok:true,revision:"3",params:{amount:1,bass:.9}}),true);
assert.equal(vm.snapshot().accepted.bass,.9);
vm.edit({amount:.4});assert.equal(pending.size,1);vm.dispose();assert.equal(pending.size,0);
const u=updates;assert.equal(vm.edit({amount:0},true),false);assert.equal(vm.receive({identity,requestId:"2"}),false);assert.equal(updates,u);
console.log("PASS ViewModel coalescing, final edit, stale ACK, dispose");
