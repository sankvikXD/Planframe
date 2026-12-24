'use strict';
// Shared deterministic validation and three-way merge; used by client and worker.
const TeamCore=(()=>{
  const MAX_BYTES=620000, MAX_NODES=1000, MAX_LINKS=5000;
  const statuses=new Set(['todo','doing','done']),colors=new Set(['blue','teal','amber','purple','rose','slate']),shapes=new Set(['rectangle','oval','diamond']),joins=new Set(['all','any']);
  const pair=(a,b)=>JSON.stringify([a,b]);
  const enc=new TextEncoder();
  const clone=v=>v===undefined?undefined:JSON.parse(JSON.stringify(v));
  const eq=(a,b)=>a===b||JSON.stringify(a)===JSON.stringify(b);
  const empty=(title='Untitled project')=>({format:'planframe',version:1,title,nodes:[],edges:[],returns:[],linkLabels:[]});
  function normalize(p){
    if(!p||p.format!=='planframe'||p.version!==1||typeof p.title!=='string'||!Array.isArray(p.nodes)||!Array.isArray(p.edges)||p.nodes.length>MAX_NODES||p.edges.length>MAX_LINKS||!Array.isArray(p.returns??[])||p.returns?.length>MAX_LINKS||!Array.isArray(p.linkLabels??[])||p.linkLabels?.length>MAX_LINKS*2)throw Error('Invalid Planframe project');
    const ids=new Set();
    const nodes=p.nodes.map(n=>{
      if(!n||typeof n.id!=='string'||!n.id||n.id.length>200||ids.has(n.id)||!Number.isFinite(n.x)||!Number.isFinite(n.y)||typeof n.title!=='string'||typeof n.note!=='string'||!statuses.has(n.status))throw Error('Invalid block');
      ids.add(n.id);const clamp=v=>Math.min(1e7,Math.max(-1e7,v));
      return {id:n.id,x:clamp(n.x),y:clamp(n.y),title:n.title.slice(0,100),note:n.note.slice(0,4000),status:n.status,
        ...(typeof n.label==='string'&&n.label.trim()?{label:n.label.trim().slice(0,32)}:{}),
        ...(colors.has(n.color)?{color:n.color}:{}),...(shapes.has(n.shape)?{shape:n.shape}:{}),...(joins.has(n.join)?{join:n.join}:{})};
    });
    const used=new Set();
    function cleanLinks(list){return list.map(e=>{if(!Array.isArray(e)||e.length!==2||!ids.has(e[0])||!ids.has(e[1])||e[0]===e[1]||used.has(pair(...e)))throw Error('Invalid or conflicting link');used.add(pair(...e));return [e[0],e[1]];});}
    const edges=cleanLinks(p.edges),returns=cleanLinks(p.returns??[]);
    const metas=new Set(),linkLabels=[];
    for(const l of p.linkLabels??[]){if(!l||typeof l.label!=='string'||!used.has(pair(l.from,l.to))||metas.has(pair(l.from,l.to)))throw Error('Invalid link details');
      metas.add(pair(l.from,l.to));const label=l.label.trim().slice(0,80),kind=['dependency','conditional'].includes(l.kind)?l.kind:undefined,state=['met','not_met'].includes(l.state)?l.state:undefined;
      if(label||kind||state)linkLabels.push({from:l.from,to:l.to,label,...(kind?{kind}:{}),...(state?{state}:{})});}
    const indegree=new Map(nodes.map(n=>[n.id,0])),next=new Map(nodes.map(n=>[n.id,[]]));
    for(const [a,b] of edges){next.get(a).push(b);indegree.set(b,indegree.get(b)+1);}
    const frontier=nodes.filter(n=>!indegree.get(n.id)).map(n=>n.id);let seen=0;
    for(let i=0;i<frontier.length;i++){seen++;for(const b of next.get(frontier[i])){const d=indegree.get(b)-1;indegree.set(b,d);if(!d)frontier.push(b);}}
    if(seen!==nodes.length)throw Error('Circular dependency; use a Return link');
    const result={format:'planframe',version:1,title:p.title.slice(0,90)||'Untitled',nodes,edges,returns,linkLabels};
    if(enc.encode(JSON.stringify(result)).byteLength>MAX_BYTES)throw Error('Room is over the 620 KB project limit');
    return result;
  }
  function merge(base,local,remote){
    const conflicts=[];base=normalize(base);local=normalize(local);remote=normalize(remote);
    function scalar(a,b,c,where){
      if(eq(a,b))return clone(c);
      if(eq(a,c)||eq(b,c))return clone(b);
      conflicts.push(where);return clone(c);
    }
    function map(list,key){return new Map(list.map(n=>[key(n),n]));}
    function entities(a,b,c,key,mergeOne){
      const am=map(a,key),bm=map(b,key),cm=map(c,key),order=new Set([...cm.keys(),...bm.keys(),...am.keys()]),out=[];
      for(const id of order){const item=mergeOne(am.get(id),bm.get(id),cm.get(id),id);if(item!==undefined)out.push(item);}return out;
    }
    const nodes=entities(base.nodes,local.nodes,remote.nodes,n=>n.id,(a,b,c,id)=>{
      if(!a||!b||!c)return scalar(a,b,c,'block '+id);
      const n={id};for(const field of ['x','y','title','note','status','label','color','shape','join']){const value=scalar(a[field],b[field],c[field],(a.title||id)+' / '+field);if(value!==undefined)n[field]=value;}return n;
    });
    const links=p=>[...p.edges.map(e=>({from:e[0],to:e[1],type:'edge'})),...p.returns.map(e=>({from:e[0],to:e[1],type:'return'}))];
    const lk=l=>pair(l.from,l.to),linkList=entities(links(base),links(local),links(remote),lk,(a,b,c,id)=>scalar(a,b,c,'link '+id));
    const linkLabels=entities(base.linkLabels,local.linkLabels,remote.linkLabels,lk,(a,b,c,id)=>scalar(a,b,c,'link details '+id));
    const title=scalar(base.title,local.title,remote.title,'project title');
    if(conflicts.length)return {ok:false,conflicts:conflicts.slice(0,10)};
    try{return {ok:true,project:normalize({format:'planframe',version:1,title,nodes,edges:linkList.filter(l=>l.type==='edge').map(l=>[l.from,l.to]),returns:linkList.filter(l=>l.type==='return').map(l=>[l.from,l.to]),linkLabels})};}
    catch(e){return {ok:false,conflicts:[e.message]};}
  }
  return {MAX_BYTES,empty,normalize,merge,eq,clone};
})();
if(typeof module!=='undefined'&&module.exports)module.exports=TeamCore;
