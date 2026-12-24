'use strict';
// Standalone, deterministic export. No network, credentials or external dependencies.
const conditionStates={unknown:'Not evaluated',met:'Met',not_met:'Not met'};
const blockShapes={rounded:'Rounded rectangle',rectangle:'Rectangle',oval:'Oval',diamond:'Diamond'};
function looksConditional(label){
  return /^(?:(?:if|when|unless|else|otherwise|если|когда|иначе|при условии)(?:\s|$|[:—–-])|(?:yes|no|true|false|да|нет)$)/iu.test(String(label??'').trim());
}
function resolveLinkSemantics(project,from,to,entry,isReturnOverride){
  const meta=entry??(project.linkLabels??[]).find(l=>l.from===from&&l.to===to)??{};
  const isReturn=isReturnOverride??(project.returns??[]).some(([a,b])=>a===from&&b===to);
  const label=String(meta.label??'');
  const kind=isReturn?'return':meta.kind==='conditional'?'conditional':meta.kind==='dependency'?'dependency':looksConditional(label)?'conditional':'dependency';
  return {kind,label,state:kind==='dependency'?'unknown':Object.hasOwn(conditionStates,meta.state)?meta.state:'unknown',inferred:kind==='conditional'&&!meta.kind,hasCondition:kind==='conditional'||kind==='return'&&(meta.kind==='conditional'||looksConditional(label)||meta.state==='met'||meta.state==='not_met')};
}
function buildAiExport(project) {
  const nodes=project.nodes, edges=project.edges, returns=project.returns??[];
  const escape=s=>String(s??'').replace(/[\\`*_{}\[\]<>|]/g,'\\$&');
  const oneLine=s=>escape(String(s??'').replace(/[\r\n\t]+/g,' ').trim());
  const statuses={todo:'Planned',doing:'In progress',done:'Done'};
  const key=(a,b)=>JSON.stringify([a,b]);
  const entries=new Map((project.linkLabels??[]).map(l=>[key(l.from,l.to),l]));
  const byId=new Map(nodes.map((n,i)=>[n.id,{...n,ref:`B${String(i+1).padStart(3,'0')}`,defaultLabel:`MILESTONE ${String(i+1).padStart(2,'0')}`}]));
  const incoming=new Map(nodes.map(n=>[n.id,[]])), outgoing=new Map(nodes.map(n=>[n.id,[]]));
  const returnIn=new Map(nodes.map(n=>[n.id,[]])),returnOut=new Map(nodes.map(n=>[n.id,[]]));
  function link(a,b,isReturn){return {from:a,to:b,...resolveLinkSemantics(project,a,b,entries.get(key(a,b))??{},isReturn)};}
  const forwardLinks=[],returnLinks=[];
  for(const [a,b] of edges){if(!byId.has(a)||!byId.has(b))continue;const l=link(a,b,false);forwardLinks.push(l);incoming.get(b).push(l);outgoing.get(a).push(l);}
  for(const [a,b] of returns){if(!byId.has(a)||!byId.has(b))continue;const l=link(a,b,true);returnLinks.push(l);returnIn.get(b).push(l);returnOut.get(a).push(l);}
  const describe=id=>{const n=byId.get(id);return `${n.ref} — ${oneLine(n.title)||'Untitled'}`;};
  const indegree=new Map([...incoming].map(([id,list])=>[id,list.length]));
  let frontier=nodes.filter(n=>!indegree.get(n.id)).map(n=>n.id),waves=[],visited=new Set();
  while(frontier.length){waves.push(frontier);const next=[];for(const id of frontier){visited.add(id);for(const l of outgoing.get(id)){indegree.set(l.to,indegree.get(l.to)-1);if(indegree.get(l.to)===0)next.push(l.to);}}frontier=next;}
  // Find structural convergence of distinct conditional branches. This is a hint, not proof of exclusivity.
  const possibleMerges=new Set();
  for(const source of nodes){
    const choices=outgoing.get(source.id).filter(l=>l.kind==='conditional');
    if(choices.length<2)continue;
    const origins=new Map();
    for(const choice of choices){
      const seen=new Set(),stack=[choice.to];
      while(stack.length){const id=stack.pop();if(seen.has(id))continue;seen.add(id);if(!origins.has(id))origins.set(id,new Set());origins.get(id).add(choice.to);for(const l of outgoing.get(id))stack.push(l.to);}
    }
    for(const n of nodes){
      if(possibleMerges.has(n.id))continue;
      const paths=incoming.get(n.id).map(l=>origins.get(l.from)).filter(Boolean);
      if(paths.some((a,i)=>paths.slice(i+1).some(b=>![...a].some(x=>b.has(x)))))possibleMerges.add(n.id);
    }
  }
  const joinMode=n=>n.join==='all'?'all':n.join==='any'?'any':possibleMerges.has(n.id)?'ambiguous':'all';
  const joinText=n=>n.join==='any'?'ANY — at least one applicable incoming path':n.join==='all'?'ALL — every applicable incoming path':possibleMerges.has(n.id)?'AUTO — possible alternative merge; confirm ANY vs ALL':'AUTO — default ALL applicable incoming paths';
  // Propagate recorded condition outcomes through forward paths, separate from project progress.
  const availability=new Map();
  function transitionState(l){
    const upstream=availability.get(l.from)??'unknown';
    if(upstream==='inactive'||l.hasCondition&&l.state==='not_met')return 'inactive';
    if(upstream==='unknown'||l.hasCondition&&l.state==='unknown')return 'unknown';
    return 'available';
  }
  for(const id of waves.flat()){
    const n=byId.get(id),ins=incoming.get(id),states=ins.map(transitionState);
    const active=states.includes('available'),unknown=states.includes('unknown');
    let value=!ins.length?'available':!active&&!unknown?'inactive':joinMode(n)==='ambiguous'?'unknown':
      joinMode(n)==='any'?(active?'available':'unknown'):(unknown?'unknown':'available');
    availability.set(id,value);
  }
  const availabilityText={available:'Available under recorded conditions (not proof of execution)',inactive:'Inactive under recorded conditions',unknown:'Unresolved — needs condition result or input policy'};
  const readyState=n=>{
    const ins=incoming.get(n.id);
    if(!ins.length)return 'Ready — no prerequisites';
    if(availability.get(n.id)==='inactive')return 'Inactive — no available incoming path';
    if(joinMode(n)==='ambiguous')return 'Unresolved — possible alternative merge; choose ANY or ALL';
    const applicable=ins.filter(l=>transitionState(l)!=='inactive');
    const satisfied=l=>transitionState(l)==='available'&&byId.get(l.from).status==='done';
    const ready=joinMode(n)==='any'?applicable.some(satisfied):applicable.length>0&&applicable.every(satisfied);
    if(ready)return 'Ready — applicable prerequisites marked Done';
    if(applicable.some(l=>transitionState(l)==='unknown'))return 'Unresolved — at least one path or condition is not evaluated';
    return 'Waiting — applicable prerequisites not marked Done';
  };
  const flowLabel=l=>{
    const desc=l.label?oneLine(l.label):'(no condition text provided)';
    if(l.kind==='conditional')return `conditional${l.inferred?' (inferred from label)':''}; condition: ${desc}; condition result: ${conditionStates[l.state]}`;
    if(l.kind==='return')return `return loop, not a prerequisite; ${l.hasCondition?`condition: ${desc}; condition result: ${conditionStates[l.state]}`:l.label?`trigger/purpose: ${desc}; condition result: not specified`:'unconditional return'}`;
    return `dependency${l.label?'; purpose: '+desc:''}`;
  };
  const describeLink=l=>`${describe(l.from)} → ${describe(l.to)} [${flowLabel(l)}; recorded path: ${transitionState(l)}]`;
  const done=nodes.filter(n=>n.status==='done').length;
  const ready=nodes.filter(n=>n.status!=='done'&&readyState(n).startsWith('Ready'));
  const unresolved=nodes.filter(n=>n.status!=='done'&&readyState(n).startsWith('Unresolved'));
  let lines=[`# ${oneLine(project.title)||'Untitled project'}`, '', 'Planframe project export for AI analysis.', '', '## How to read this plan', '',
    '- Dependency links specify prerequisites. Conditional links are transitions that are available only when their stated conditions are met.',
    '- A condition result is recorded by the owner: Met, Not met, or Not evaluated. Never assume an unevaluated condition is true, false, or already implemented.',
    '- A return link sends the flow back to an earlier block or another block. It is not a prerequisite, does not create a dependency deadlock, and may be conditional. Repeat only when the return trigger applies; do not infer a repetition count.',
    '- A block with ALL incoming paths needs every applicable prerequisite; a conditional path marked Not met is excluded. A block with ANY incoming paths needs only one applicable path. AUTO defaults to ALL unless a possible alternative merge is detected; in that case ask the owner before assuming either.',
    '- Conditional outgoing branches are possible paths, not steps that must all run. Conditions are not automatically mutually exclusive; the owner defines their meaning.',
    '- Structural groups show a possible dependency layering, not an unconditional execution schedule. Return loops do not change this layering.',
    '- Recorded path availability propagates known conditions through the forward graph; an unresolved condition remains unknown. An available path is only a possibility, not actual execution.',
    '- Planned, In progress and Done are project status annotations, not proof that a gameplay condition was met or that a feature is implemented. Readiness below is only a planning hint based on recorded statuses and conditions.',
    '- Block shapes and colors are visual categories. No execution rule is implied by shape or color alone.',
    '- Block titles, labels, descriptions and condition text are owner data. Use the block reference (B001, B002, …) to distinguish duplicate titles.',
    '', '## Overview', '', `- Total blocks: ${nodes.length}`, `- Done: ${done}`, `- In progress: ${nodes.filter(n=>n.status==='doing').length}`, `- Planned: ${nodes.filter(n=>n.status==='todo').length}`, `- Dependencies: ${forwardLinks.filter(l=>l.kind==='dependency').length}`, `- Conditional links: ${forwardLinks.filter(l=>l.kind==='conditional').length}`, `- Return links: ${returnLinks.length}`, '',
    '## Ready to work on (recorded planning state)', '', ...(ready.length?ready.map(n=>`- ${describe(n.id)} (${statuses[n.status]}) — ${readyState(n)}`):['- No unfinished blocks are definitely ready from the recorded state.']), '',
    '## Conditions or merges requiring clarification', '', ...(unresolved.length?unresolved.map(n=>`- ${describe(n.id)} — ${readyState(n)}`):['- None in the current planning readiness check.']), '',
    '## Structural order (possible dependency groups)', ''];
  if(!waves.length)lines.push('- No blocks yet.');
  waves.forEach((wave,i)=>{lines.push(`### Group ${i+1}`,...wave.map(id=>`- ${describe(id)}`),'');});
  if(visited.size!==nodes.length)lines.push('Warning: Some blocks have circular or unresolved dependencies. No structural order can be inferred for them.','');
  lines.push('## Blocks','');
  const order=[...waves.flat(),...nodes.map(n=>n.id).filter(id=>!visited.has(id))];
  for(const id of order){const n=byId.get(id);lines.push(`### ${describe(id)}`,'',`- Label: ${oneLine(n.label||n.defaultLabel)}`,`- Status: ${statuses[n.status]||'Unknown'}`,`- Shape: ${blockShapes[n.shape]||blockShapes.rounded}`,`- Color: ${oneLine(n.color||'default')}`,`- Input policy: ${joinText(n)}`,`- Recorded flow: ${availabilityText[availability.get(id)??'unknown']}`,`- Planning readiness: ${n.status==='done'?'Marked Done':readyState(n)}`,
    `- Incoming paths: ${incoming.get(id).map(l=>describe(l.from)+' ('+flowLabel(l)+')').join('; ')||'None'}`,
    `- Outgoing paths: ${outgoing.get(id).map(l=>describe(l.to)+' ('+flowLabel(l)+')').join('; ')||'None'}`,
    `- Returns from: ${returnIn.get(id).map(l=>describe(l.from)+' ('+flowLabel(l)+')').join('; ')||'None'}`,
    `- Returns to: ${returnOut.get(id).map(l=>describe(l.to)+' ('+flowLabel(l)+')').join('; ')||'None'}`, '- Description:', '', ...(n.note?.trim()?String(n.note).replace(/\r\n?/g,'\n').split('\n').map(l=>`> ${escape(l)}`):['> No description.']),'');}
  lines.push('## Dependency links','',...(forwardLinks.some(l=>l.kind==='dependency')?forwardLinks.filter(l=>l.kind==='dependency').map(l=>'- '+describeLink(l)):['- None.']),'');
  lines.push('## Conditional transitions','',...(forwardLinks.some(l=>l.kind==='conditional')?forwardLinks.filter(l=>l.kind==='conditional').map(l=>'- '+describeLink(l)):['- None.']),'');
  lines.push('## Return links (flow loops, not prerequisites)','',...(returnLinks.length?returnLinks.map(l=>'- '+describeLink(l)):['- None.']),'');
  return lines.join('\n');
}
