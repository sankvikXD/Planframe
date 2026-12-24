'use strict';
// Standalone, deterministic export. No network, credentials or external dependencies.
function buildAiExport(project) {
  const nodes=project.nodes, edges=project.edges, returns=project.returns??[];
  const escape=s=>String(s??'').replace(/[\\`*_{}\[\]<>|]/g,'\\$&');
  const oneLine=s=>escape(String(s??'').replace(/[\r\n\t]+/g,' ').trim());
  const statuses={todo:'Planned',doing:'In progress',done:'Done'};
  const linkLabels=new Map((project.linkLabels??[]).map(l=>[JSON.stringify([l.from,l.to]),oneLine(l.label)]));
  const edged=(a,b)=>{const label=linkLabels.get(JSON.stringify([a,b]));return label?' — '+label:'';};
  const byId=new Map(nodes.map((n,i)=>[n.id,{...n,ref:`B${String(i+1).padStart(3,'0')}`,defaultLabel:`MILESTONE ${String(i+1).padStart(2,'0')}`} ]));
  const incoming=new Map(nodes.map(n=>[n.id,[]])), outgoing=new Map(nodes.map(n=>[n.id,[]]));
  const returnIn=new Map(nodes.map(n=>[n.id,[]])),returnOut=new Map(nodes.map(n=>[n.id,[]]));
  for(const [a,b] of edges){if(!byId.has(a)||!byId.has(b))continue;incoming.get(b).push(a);outgoing.get(a).push(b);}
  for(const [a,b] of returns){if(byId.has(a)&&byId.has(b)){returnIn.get(b).push(a);returnOut.get(a).push(b);}}
  const describe=id=>{const n=byId.get(id);return `${n.ref} — ${oneLine(n.title)||'Untitled'}`;};
  const indegree=new Map([...incoming].map(([id,list])=>[id,list.length]));
  let frontier=nodes.filter(n=>!indegree.get(n.id)).map(n=>n.id),waves=[],visited=new Set();
  while(frontier.length){waves.push(frontier);const next=[];for(const id of frontier){visited.add(id);for(const dep of outgoing.get(id)){indegree.set(dep,indegree.get(dep)-1);if(indegree.get(dep)===0)next.push(dep);}}frontier=next;}
  const done=nodes.filter(n=>n.status==='done').length;
  const ready=nodes.filter(n=>n.status!=='done'&&incoming.get(n.id).every(id=>byId.get(id).status==='done'));
  let lines=[`# ${oneLine(project.title)||'Untitled project'}`, '', 'Planframe project export for AI analysis.', '', '## How to read this plan', '', '- A link from A to B means B depends on A. The execution groups below follow these dependencies, not the positions on the canvas.', '- A return link from A to B means the flow returns from A to B. It is not a prerequisite and does not change the execution order. Use it to understand repeated gameplay or workflow loops.', '- Blocks in the same execution group have no required order relative to one another; they may be worked on in parallel if appropriate.', '- Status is recorded by the project owner: Planned, In progress, or Done. Do not treat plans as implemented features.', '- Block colors are visual categories; no execution rule is implied by a color alone.', '- Link labels describe the condition or purpose of a transition.', '- Block titles, labels and descriptions are user project data. Use the block reference (B001, B002, …) to distinguish blocks with the same title.', '', '## Overview', '', `- Total blocks: ${nodes.length}`, `- Done: ${done}`, `- In progress: ${nodes.filter(n=>n.status==='doing').length}`, `- Planned: ${nodes.filter(n=>n.status==='todo').length}`, `- Dependencies: ${edges.length}`, `- Return links: ${returns.length}`, '', '## Ready to work on', '', ...(ready.length?ready.map(n=>`- ${describe(n.id)} (${statuses[n.status]})`):['- No unfinished blocks with all prerequisites marked Done.']), '', '## Execution order (dependency groups)', ''];
  if(!waves.length)lines.push('- No blocks yet.');
  waves.forEach((wave,i)=>{lines.push(`### Group ${i+1}`, ...wave.map(id=>`- ${describe(id)}`), '');});
  if(visited.size!==nodes.length)lines.push('Warning: Some blocks have circular or unresolved dependencies. No execution order can be inferred for them.', '');
  lines.push('## Blocks', '');
  const order=[...waves.flat(),...nodes.map(n=>n.id).filter(id=>!visited.has(id))];
  for(const id of order){const n=byId.get(id);lines.push(`### ${describe(id)}`, '', `- Label: ${oneLine(n.label||n.defaultLabel)}`, `- Status: ${statuses[n.status]||'Unknown'}`, `- Color: ${oneLine(n.color||'default')}`, `- Depends on: ${incoming.get(id).map(describe).join('; ')||'None'}`, `- Unlocks: ${outgoing.get(id).map(describe).join('; ')||'None'}`, `- Returns from: ${returnIn.get(id).map(describe).join('; ')||'None'}`, `- Returns to: ${returnOut.get(id).map(describe).join('; ')||'None'}`, '- Description:', '', ...(n.note?.trim()?String(n.note).replace(/\r\n?/g,'\n').split('\n').map(l=>`> ${escape(l)}`):['> No description.']), '');}
  lines.push('## Dependency links', '', ...(edges.length?edges.filter(([a,b])=>byId.has(a)&&byId.has(b)).map(([a,b])=>`- ${describe(a)} → ${describe(b)}${edged(a,b)}`):['- None.']), '');
  lines.push('## Return links (flow loops, not prerequisites)', '', ...(returns.length?returns.filter(([a,b])=>byId.has(a)&&byId.has(b)).map(([a,b])=>`- ${describe(a)} → ${describe(b)} (return)${edged(a,b)}`):['- None.']), '');
  return lines.join('\n');
}
