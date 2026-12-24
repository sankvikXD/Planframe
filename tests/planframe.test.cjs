const vm=require('vm'), fs=require('fs'), assert=require('assert/strict');
class El {
 constructor(){this.handlers={};this.style={setProperty(){}};this.attrs={};this.classList={add(){},remove(){},toggle(){}};this.dataset={};this.clientWidth=1000;this.clientHeight=700;this.width=160;this.height=88;}
 setAttribute(k,v){this.attrs[k]=v} addEventListener(k,f){(this.handlers[k]??=[]).push(f)} emit(k,e={}){for(const f of this.handlers[k]??[])f({type:k,target:this,preventDefault(){},stopPropagation(){},...e})}
 replaceChildren(){} append(){} closest(){return null} getBoundingClientRect(){return {left:0,top:0}} getContext(){return new Proxy({}, {get:()=>()=>{}})} setPointerCapture(){this.capture=true} hasPointerCapture(){return this.capture} releasePointerCapture(){this.capture=false}
}
const els=new Map(), get=id=>els.get(id)||els.set(id,new El()).get(id);
const window=new El(), document=new El();document.getElementById=get;
const ctx=vm.createContext({window,document,matchMedia:()=>({matches:true}),localStorage:{getItem(){return null}},requestAnimationFrame:()=>1,cancelAnimationFrame(){},setTimeout(){},clearTimeout(){},console});
vm.runInContext(fs.readFileSync('docs/app.js','utf8'),ctx);
const state=()=>vm.runInContext('({mode,marqueeMode,shiftDown,mDown,spaceDown,drag,selected:[...selectedIds]})',ctx);
const active=id=>get(id).attrs['aria-pressed']==='true';
const key=(type,key,code,extra={})=>window.emit(type,{key,code,...extra});
const ptr=(type,x,y,extra={})=>get('canvas').emit(type,{clientX:x,clientY:y,pointerId:1,button:0,...extra});
assert(active('selectMode'));
key('keydown','Shift','ShiftLeft',{shiftKey:true});assert(active('marquee'));
ptr('pointerdown',10,20,{shiftKey:true});ptr('pointermove',300,300,{shiftKey:true});assert(state().drag.box);assert(!get('selectionBox').hidden);
key('keyup','Shift','ShiftLeft',{shiftKey:false});assert(active('selectMode'));assert.equal(state().drag,null);assert(get('selectionBox').hidden);assert(!get('canvas').capture);
key('keydown','b','KeyB');assert(active('addNode'));
key('keydown','m','KeyM');assert(active('marquee'));
ptr('pointerdown',50,50);ptr('pointermove',200,200);ptr('pointerup',200,200);assert(active('marquee'));
key('keydown','m','KeyM',{repeat:true});assert(active('marquee'));
key('keyup','m','KeyM');assert(active('addNode'));
key('keydown',' ','Space');assert(active('selectMode'));
ptr('pointerdown',50,50);ptr('pointermove',100,120);assert(state().drag.pan);key('keyup',' ','Space');assert.equal(state().drag,null);assert(active('addNode'));
key('keydown','m','KeyM');window.emit('blur');assert(!state().mDown);assert(active('addNode'));
get('marquee').onclick();assert(active('marquee'));ptr('pointerdown',10,10);ptr('pointerup',100,100);assert(active('selectMode'));
console.log('PASS: Shift hold/release, release mid-drag, M repeats, previous tool restoration, Space pan, blur cleanup, toolbar selection.');
vm.runInContext(fs.readFileSync('docs/export.js','utf8'),ctx);
const roundtrip=vm.runInContext(`(() => {const p=blankProject();p.title='Excavation';p.nodes.push({id:'a',title:'NPC',note:'Give quest',status:'done',x:0,y:0},{id:'b',title:'Quest',note:'Find artifact',status:'todo',x:100,y:100,color:'teal'});p.edges.push(['a','b']);p.returns.push(['b','a']);p.linkLabels.push({from:'b',to:'a',label:'Hand in'});const copy=validate(JSON.parse(JSON.stringify(p)));return {same:JSON.stringify(copy)===JSON.stringify(p),md:buildAiExport(copy),count:copy.nodes.length,returns:copy.returns.length};})()`,ctx);
assert.equal(roundtrip.count,2);assert.equal(roundtrip.returns,1);assert(roundtrip.md.includes('Hand in'));assert(roundtrip.md.includes('NPC'));assert(roundtrip.md.includes('Quest'));
console.log('PASS: .pln round-trip and AI export with return link and label.');
