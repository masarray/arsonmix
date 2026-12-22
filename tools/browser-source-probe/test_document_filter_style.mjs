// SPDX-License-Identifier: AGPL-3.0-only
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { runInNewContext } from 'node:vm';
import assert from 'node:assert/strict';

const text = readFileSync(new URL('./document_filter_style.inc', import.meta.url), 'utf8');
const source = /^R"JS\(([\s\S]*)\)JS"\s*$/.exec(text)[1];
function fixture() {
  const location = { href: 'https://fixture.example/watch' };
  const pageSheet = {};
  const document = { adoptedStyleSheets: [pageSheet] };
  class CSSStyleSheet {
    cssRules = [];
    insertRule(rule) {
      if (rule.startsWith('!')) throw new SyntaxError();
      this.cssRules.push(rule);
    }
  }
  const factory = runInNewContext(source, { document, location, CSSStyleSheet });
  return { location, pageSheet, document, apply: factory() };
}
test('inserts bounded plain CSS and removes only its own sheet on Off', () => {
  const { location, document, pageSheet, apply } = fixture();
  apply(location.href, ['.ad', '!.invalid', '.another', 'x{color:red}', 'x/*', 'x\\']);
  assert.deepEqual(document.adoptedStyleSheets[1].cssRules,
    ['.ad{display:none!important}', '.another{display:none!important}']);
  apply(location.href, []);
  assert.equal(document.adoptedStyleSheets.length, 1);
  assert.equal(document.adoptedStyleSheets[0], pageSheet);
});
test('stale URL is ignored and a refresh replaces rather than accumulates', () => {
  const { location, document, apply } = fixture();
  apply('https://fixture.example/old', ['.ad']);
  assert.equal(document.adoptedStyleSheets.length, 1);
  apply(location.href, ['.before']);
  apply(location.href, ['.after']);
  assert.equal(document.adoptedStyleSheets.length, 2);
  assert.deepEqual(document.adoptedStyleSheets[1].cssRules, ['.after{display:none!important}']);
});

function dynamicFixture(){
  const location={href:'https://fixture.example/watch'}, timers=new Map(), page={};let seq=0,observer;
  class Element {
    constructor({id='',cls=[],tag='DIV',text=''}={}){this.nodeType=1;this.id=id;this.classList=[...cls];this.tagName=tag;this.children=[];this.text=text;this.attributes=new Map();this.isConnected=true;this.parentElement=null;}
    get innerText(){return this.text+this.children.map(c=>c.nodeType===1?c.innerText:c.data).join('');}
    append(n){this.children.push(n);n.parentElement=this;return n;}
    matches(s){return s[0]==='.'&&this.classList.includes(s.slice(1))||s[0]==='#'&&this.id===s.slice(1);}
    hasAttribute(s){return this.attributes.has(s);}setAttribute(s,v){this.attributes.set(s,v);}removeAttribute(s){this.attributes.delete(s);}
    querySelector(){return this.children.find(c=>c.tagName==='VIDEO'||c.tagName==='AUDIO')??null;}
  }
  const document={adoptedStyleSheets:[page],documentElement:new Element({tag:'HTML'}),createTreeWalker(node,what){
    const out=[];function rec(n){for(const c of n.children??[]){if(what!==1||c.nodeType===1)out.push(c);rec(c);}}rec(node);let i=0;return {nextNode(){return out[i++]??null;}};
  }};
  class CSSStyleSheet {cssRules=[];insertRule(r){if(r.startsWith('!'))throw Error();this.cssRules.push(r);}}
  class MutationObserver {constructor(cb){this.cb=cb;observer=this;}observe(){this.active=true;}disconnect(){this.active=false;}}
  const apply=runInNewContext(source,{location,document,CSSStyleSheet,MutationObserver,HTMLElement:Element,setTimeout(f){timers.set(++seq,f);return seq;},clearTimeout(i){timers.delete(i);}})();
  const batches=[],query=(c,i)=>{batches.push([Array.from(c),Array.from(i)]);return true;};
  return {document,location,Element,apply,batches,query,page,timers,
    settle(){let count=0;while(timers.size&&count++<30){const [id,f]=timers.entries().next().value;timers.delete(id);f();}assert.equal(timers.size,0,'idle timer loop');},
    change(r){if(observer?.active)observer.cb([r]);},active(){return observer?.active;}};
}
test('official selector batches append, deduplicate, obey lifecycle and no idle polling',()=>{
  const f=dynamicFixture(),url=f.location.href;
  f.document.documentElement.append(new f.Element({cls:['newad'],id:'ad1'}));
  f.apply(url,['.base'],{generic:true,procedural:[]},f.query);f.settle();
  assert.deepEqual(f.batches,[[['newad'],['ad1']]]);
  f.apply(url,['.newad'],null,null,true);f.settle();
  assert.ok(f.document.adoptedStyleSheets[1].cssRules.includes('.base{display:none!important}'));
  assert.ok(f.document.adoptedStyleSheets[1].cssRules.includes('.newad{display:none!important}'));
  const x=f.document.documentElement.append(new f.Element({cls:['fresh']}));
  f.change({type:'childList',target:f.document.documentElement,addedNodes:[x]});f.settle();assert.equal(f.batches.length,2);
  f.change({type:'attributes',target:x});f.settle();assert.equal(f.batches.length,2);
  f.apply(url,['.fresh'],null,null,true);f.settle();assert.equal(f.timers.size,0);
  f.apply(url,[]);assert.equal(f.active(),false);assert.equal(f.document.adoptedStyleSheets.length,1);assert.equal(f.document.adoptedStyleSheets[0],f.page);
  f.apply(url,['.static'],{generic:false,procedural:[]},f.query);f.settle();assert.equal(f.batches.length,2);
});
test('literal official procedural hide is reversible and never hides playback subtree',()=>{
  const f=dynamicFixture(),url=f.location.href;
  const s=f.document.documentElement.append(new f.Element({cls:['panel'],text:'Sponsored offer'}));
  const ordinary=f.document.documentElement.append(new f.Element({cls:['panel'],text:'Normal content'}));
  const media=f.document.documentElement.append(new f.Element({cls:['panel'],text:'Sponsored video'}));media.append(new f.Element({tag:'VIDEO'}));
  const rule=JSON.stringify({selector:[{type:'css-selector',arg:'.panel'},{type:'has-text',arg:'Sponsored'}]});
  f.apply(url,[],{generic:false,procedural:[rule]},null);f.settle();
  assert.equal(s.attributes.size,1);assert.equal(ordinary.attributes.size,0);assert.equal(media.attributes.size,0);
  s.text='No ad';f.change({type:'characterData',target:{nodeType:3,parentElement:s}});f.settle();assert.equal(s.attributes.size,0);
  const stale=f.document.documentElement.append(new f.Element({cls:['panel'],text:'Sponsored'}));
  f.change({type:'childList',target:f.document.documentElement,addedNodes:[stale]});f.location.href='https://other.test/';f.settle();
  assert.equal(f.active(),false);assert.equal(stale.attributes.size,0);assert.equal(f.document.adoptedStyleSheets.length,1);assert.equal(f.document.adoptedStyleSheets[0],f.page);
});
