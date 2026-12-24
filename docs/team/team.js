'use strict';
// Team client: the local Planframe storage key is never read. Rooms use invite capabilities.
(()=>{
  const API='https://planframe-sankvik.consideratefly64.chatgpt.site/api/rooms', INVITE_BASE='https://sankvikxd.github.io/Planframe/team/';
  const localName='planframe.team.member.v1';
  const idOK=s=>typeof s==='string'&&/^[a-f0-9]{32}$/.test(s), tokenOK=s=>typeof s==='string'&&/^[a-f0-9]{64}$/.test(s);
  const uid=()=>crypto.randomUUID().replace(/-/g,'');
  const $t=id=>document.getElementById(id);
  const lobby=$t('teamLobby'),lobbyError=$t('teamLobbyError'),roomMenu=$t('teamRoomMenu'),member=$t('memberName'),invite=$t('joinInvite');
  const peerColors=['#78a7ff','#76d5b5','#dfaf76','#baa7f5','#ef9bac','#95c7d7'];
  let session=null,backup=null,sourceDraft=null,draftChoices=[],inFlight=false,pendingResult=null,conflict=null,timer=null,cursor=null,peerList=[],backoff=0;
  let closed=false;
  const clientId=uid(); // distinct even in two browser tabs
  TeamBackup.migrate(localStorage,clientId);
  try{member.value=localStorage.getItem(localName)||'';}catch{}
  if(!member.value)member.value='Guest '+uid().slice(0,4).toUpperCase();
  if(window.chrome?.webview)$t('localPlanframeLink').hidden=true;
  const inviteUrl=s=>INVITE_BASE+'#room='+s.id+'&key='+s.key;
  function parseInvite(raw){
    const value=String(raw||'').trim();
    let match=value.match(/^([a-f0-9]{32}):([a-f0-9]{64})$/);
    if(match)return {id:match[1],key:match[2]};
    try{const u=new URL(value);if(u.origin!==new URL(INVITE_BASE).origin||u.pathname!==new URL(INVITE_BASE).pathname)return null;const p=new URLSearchParams(u.hash.slice(1));const id=p.get('room'),key=p.get('key');return idOK(id)&&tokenOK(key)?{id,key}:null;}catch{return null;}
  }
  const fragmentCommand=location.hash?parseInvite(location.origin+location.pathname+location.hash):null;
  if(fragmentCommand)invite.value=inviteUrl(fragmentCommand);
  if(location.hash)history.replaceState(null,'',location.pathname+location.search);
  function pending(){if(!session)return false;try{return !TeamCore.eq(TeamCore.normalize(model),session.base);}catch{return true;}}
  function storeBackup(){
    if(!session)return true;
    try{
      const normalized=TeamCore.normalize(model);
      if(backup&&backup.id===session.id&&backup.key===session.key&&backup.owner===(session.owner||'')&&backup.revision===session.revision&&TeamCore.eq(backup.base,session.base)&&TeamCore.eq(backup.local,normalized)&&localStorage.getItem(backup.storageKey))return true;
      const b=TeamBackup.save(localStorage,clientId,{id:session.id,key:session.key,owner:session.owner||'',name:session.name,revision:session.revision,base:session.base,local:normalized});
      if(!b)throw Error('Storage unavailable');backup=b;
      // Preserve source drafts until their resumed changes are definitely synced.
      if(!b.pending&&!conflict&&sourceDraft&&sourceDraft.storageKey!==b.storageKey){TeamBackup.retire(localStorage,sourceDraft);sourceDraft=null;}
      return true;
    }catch(e){$t('saved').textContent='Local backup unavailable';return false;}
  }
  window.teamSave=()=>{const ok=storeBackup();if(ok&&session&&pending()){$t('saved').textContent='● Pending sync';schedule(200);}return ok;};
  function showResume(){
    const picker=$t('resumePicker'),old=picker.value;
    draftChoices=TeamBackup.visible(localStorage).sort((a,b)=>Number(b.pending)-Number(a.pending)||b.updatedAt-a.updatedAt);
    picker.replaceChildren(...draftChoices.map(d=>{const option=document.createElement('option');option.value=d.storageKey;option.textContent=d.local.title+(d.pending?' · unsynced copy':' · synced')+' · '+new Date(d.updatedAt||Date.now()).toLocaleString();return option;}));
    if(old&&draftChoices.some(d=>d.storageKey===old))picker.value=old;
    $t('resumePickerWrap').hidden=!draftChoices.length;$t('resumeRoom').hidden=!draftChoices.length;$t('exportRecovery').hidden=!draftChoices.length;
  }
  showResume();
  function setConnection(text,online){const el=$t('teamConnection');el.textContent=text;el.className=online?'online':'offline';}
  function setLobby(open){
    lobby.hidden=!open;canvas.inert=open;document.querySelector('.bar').inert=open;
    if(open){$t('teamRoomMenu').hidden=true;showResume();}
  }
  function lobbyWorking(working){for(const id of ['createRoom','joinRoom','resumeRoom','exportRecovery'])$t(id).disabled=working;}
  function userName(){const name=member.value.trim().slice(0,32)||'Guest';try{localStorage.setItem(localName,name);}catch{}return name;}
  function confirmSwitch(){
    if(!session)return true;
    if(pending()&&!storeBackup())return confirm('The local recovery copy could not be saved. Export a .pln before leaving. Leave without a recovery copy?');
    return true;
  }
  async function request(url,body,key){
    const controller=new AbortController(),timeout=setTimeout(()=>controller.abort(),12000);
    try{
      const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/json',...(key?{Authorization:'Bearer '+key}:{})},body:JSON.stringify(body),cache:'no-store',signal:controller.signal});
      const data=await r.json().catch(()=>({error:'Team is temporarily unavailable'}));return {status:r.status,data};
    }finally{clearTimeout(timeout);}
  }
  function applyProject(project,remote){
    const next=TeamCore.normalize(project);if(TeamCore.eq(next,TeamCore.normalize(model)))return;
    const prevSelection=[...selectedIds],prevLink=selectedLink&&[...selectedLink],editingNow=document.activeElement?.closest?.('.inspector input,.inspector textarea,.inspector select'),wasInspector=!$t('inspector').hidden,wasLink=!$t('linkInspector').hidden;
    model=next;
    selectedIds=new Set(prevSelection.filter(id=>get(id)));selected=selectedIds.size===1?[...selectedIds][0]:null;
    if(prevLink&&!hasLink(...prevLink))selectedLink=null;
    if(!selected)$t('inspector').hidden=true;if(!selectedLink)$t('linkInspector').hidden=true;
    if(document.activeElement!==$t('projectTitle'))$t('projectTitle').value=model.title;
    render();
    if(wasInspector&&selected&&!editingNow)openInspector();
    if(wasLink&&selectedLink&&!editingNow)openLink(...selectedLink);
    if(remote){resetHistory();} // Never undo a teammate's edit.
  }
  function startSession(meta,base,local,revision,draft=null){
    sourceDraft=draft;session={...meta,clientId,revision,base:TeamCore.normalize(base)};
    conflict=null;pendingResult=null;inFlight=false;backoff=0;closed=false;peerList=[];cursor=null;model=TeamCore.normalize(local);
    closeInspector();setMode('move');$t('projectTitle').value=model.title;render();fit(true);resetHistory();
    $t('teamConflict').hidden=true;$t('teamOwnerActions').hidden=!session.owner;
    $t('teamInvite').value=inviteUrl(session);$t('peerCount').textContent='· 1';
    setConnection('Connecting…',false);setLobby(false);storeBackup();schedule(10);
  }
  async function create(){
    if(!confirmSwitch())return;
    lobbyWorking(true);lobbyError.textContent='';
    try{const {status,data}=await request(API,{title:$t('roomTitle').value});if(status!==201)throw Error(data.error||'Could not create room');
      startSession({id:data.id,key:data.editToken,owner:data.ownerToken,name:userName()},data.project,data.project,data.revision);
      roomMenu.hidden=false;$t('teamRoomButton').setAttribute('aria-expanded','true');toast('Room created. Copy the invitation to share.');
    }catch(e){lobbyError.textContent=e.name==='AbortError'?'Connection timed out. Try again.':e.message||'Unable to connect';}finally{lobbyWorking(false);}
  }
  async function join(meta,draft=null){
    if(!meta){lobbyError.textContent='Paste a valid Planframe Team invitation.';return;}
    if(!confirmSwitch())return;
    lobbyWorking(true);lobbyError.textContent='';
    try{
      const name=userName();
      const {status,data}=await request(API+'/'+meta.id+'/sync',{revision:-1,clientId,name},meta.key);
      if(status!==200)throw Error(data.error||'Could not join room');
      const knownOwner=TeamBackup.list(localStorage).find(b=>b.id===meta.id&&b.owner)?.owner||'';
      if(draft)startSession({id:meta.id,key:meta.key,owner:draft.owner||knownOwner,name},draft.base,draft.local,draft.revision,draft);
      else startSession({id:meta.id,key:meta.key,owner:knownOwner,name},data.project,data.project,data.revision);
      renderPeers(data.peers||[]);
    }catch(e){lobbyError.textContent=e.name==='AbortError'?'Connection timed out. Try again.':e.message||'Unable to connect';}finally{lobbyWorking(false);}
  }
  $t('createRoom').onclick=create;
  $t('joinRoom').onclick=()=>join(parseInvite(invite.value));
  $t('resumeRoom').onclick=()=>{const draft=draftChoices.find(d=>d.storageKey===$t('resumePicker').value);if(draft){const newInvite=parseInvite(invite.value);join({id:draft.id,key:newInvite?.id===draft.id?newInvite.key:draft.key},draft);}};
  $t('exportRecovery').onclick=()=>{const draft=draftChoices.find(d=>d.storageKey===$t('resumePicker').value);if(!draft)return;const filename=(draft.local.title.replace(/[\\/:*?"<>|\r\n]/g,'_')||'Recovered project')+'-recovery.pln';exportFile(filename,JSON.stringify(draft.local,null,2),'application/json','Recovery copy exported.');};
  function schedule(ms){
    clearTimeout(timer);if(!session||closed)return;timer=setTimeout(sync,ms);
  }
  function renderPeers(peers){
    peerList=peers;$t('peerCount').textContent='· '+Math.max(1,peers.length);
    const list=$t('teamPeople');list.replaceChildren();
    for(const p of peers){const row=document.createElement('div');row.className='team-person';const dot=document.createElement('i');dot.style.setProperty('--peer-color',peerColors[parseInt(p.id.slice(0,4),16)%peerColors.length]);const name=document.createElement('span');name.textContent=p.name+(p.id===clientId?' (you)':'');row.append(dot,name);list.append(row);}
    const overlay=$t('teamCursors');overlay.replaceChildren();
    for(const p of peers){if(p.id===clientId||!Number.isFinite(p.x)||!Number.isFinite(p.y))continue;const el=document.createElement('div');el.className='team-cursor';el.style.left=p.x+'px';el.style.top=p.y+'px';el.style.setProperty('--peer-color',peerColors[parseInt(p.id.slice(0,4),16)%peerColors.length]);const icon=document.createElementNS('http://www.w3.org/2000/svg','svg');icon.setAttribute('viewBox','0 0 18 22');const path=document.createElementNS('http://www.w3.org/2000/svg','path');path.setAttribute('d','M2 1L16 13L9 14L6 21Z');icon.append(path);const label=document.createElement('span');label.textContent=p.name;el.append(icon,label);overlay.append(el);}
  }
  function showConflict(remote,revision,items){
    conflict={remote:TeamCore.normalize(remote),revision};
    $t('teamConflict').hidden=false;
    $t('teamConflictText').textContent='You and a teammate edited the same part: '+(items?.slice(0,3).join(', ')||'overlapping changes')+'. Your current copy is preserved. Save it before accepting the shared version.';
    $t('saved').textContent='● Conflict — local copy';setConnection('Conflict',false);storeBackup();
  }
  function processResult(result){
    if(!session||result.session!==session)return;
    const {status,data,sent,base}=result;
    if(status===409&&data.project){showConflict(data.project,data.revision,data.conflicts);return;}
    if(status===404){setConnection('Invite expired',false);$t('saved').textContent='● Offline copy';closed=true;toast('Invitation expired or room closed. Save your local copy.');storeBackup();return;}
    if(status!==200){throw Error(data.error||'Sync failed');}
    backoff=0;renderPeers(data.peers||[]);
    if(conflict){
      if(data.project)conflict={remote:TeamCore.normalize(data.project),revision:data.revision};setConnection('Conflict',false);return;
    }
    const remote=data.project?TeamCore.normalize(data.project):base,current=TeamCore.normalize(model);
    const merged=TeamCore.merge(sent,current,remote);
    if(!merged.ok){showConflict(remote,data.revision,merged.conflicts);return;}
    session.base=remote;session.revision=data.revision;
    applyProject(merged.project,!TeamCore.eq(remote,sent));storeBackup();setConnection('Online',true);
    $t('saved').textContent=pending()?'● Pending sync':'● Synced';
  }
  async function sync(){
    if(!session||closed||inFlight)return;
    if(pendingResult){if(drag){schedule(200);return;}const r=pendingResult;pendingResult=null;try{processResult(r);}catch{setConnection('Offline',false);}}
    if(drag){schedule(250);return;}
    const active=session,usedKey=active.key;inFlight=true;
    try{
      const sent=TeamCore.normalize(model),base=TeamCore.clone(active.base);
      const dirty=!conflict&&!TeamCore.eq(sent,base);
      const payload={revision:conflict?conflict.revision:active.revision,clientId,name:active.name,cursor:document.hidden?null:cursor};
      if(dirty){payload.base=base;payload.local=sent;}
      const {status,data}=await request(API+'/'+active.id+'/sync',payload,usedKey);
      if(session!==active||active.key!==usedKey)return;
      const result={session:active,status,data,sent,base};
      if(drag)pendingResult=result;else processResult(result);
    }catch(e){
      if(session!==active)return;
      backoff=Math.min(backoff+1,4);setConnection(e.name==='AbortError'?'Timeout':'Offline',false);
      $t('saved').textContent=storeBackup()?'● Offline copy':'Local backup unavailable';
    }finally{
      if(session===active){inFlight=false;schedule(pendingResult?200:backoff?Math.min(15000,1000*2**backoff):document.hidden?7000:1500);}
    }
  }
  canvas.addEventListener('pointermove',e=>{if(!session||e.target.closest?.('.inspector,.team-conflict,.canvas-top,.canvas-bottom'))return;const p=point(e);cursor={x:(p.x-camera.x)/camera.s,y:(p.y-camera.y)/camera.s};});
  canvas.addEventListener('pointerleave',()=>cursor=null);
  window.addEventListener('online',()=>schedule(100));document.addEventListener('visibilitychange',()=>schedule(100));
  $t('exportConflict').onclick=()=>downloadPlan();
  $t('acceptShared').onclick=()=>{if(!session||!conflict||!confirm('Replace your local conflicting copy with the latest shared version? Save your copy first if needed.'))return;const c=conflict;conflict=null;session.revision=c.revision;session.base=c.remote;applyProject(c.remote,true);resetHistory();$t('teamConflict').hidden=true;storeBackup();schedule(10);};
  $t('teamRoomButton').onclick=e=>{e.stopPropagation();roomMenu.hidden=!roomMenu.hidden;$t('teamRoomButton').setAttribute('aria-expanded',String(!roomMenu.hidden));};
  document.addEventListener('pointerdown',e=>{if(!e.target.closest('.team-menu-wrap')){roomMenu.hidden=true;$t('teamRoomButton').setAttribute('aria-expanded','false');}});
  $t('copyInvite').onclick=async()=>{if(!session)return;try{await navigator.clipboard.writeText(inviteUrl(session));toast('Invite link copied.');}catch{const field=$t('teamInvite');field.focus();field.select();if(document.execCommand('copy'))toast('Invite link copied.');else toast('Copy the selected invitation manually.');}};
  function leave(){
    if(session&&(pending()||conflict)){const safe=storeBackup();if(!confirm(safe?'Your changes have not fully synced. Keep the local backup and leave? You can resume this local copy.':'The recovery copy could not be saved. Export a .pln first. Leave without a backup?'))return;}
    if(session)storeBackup();clearTimeout(timer);closed=true;session=null;sourceDraft=null;pendingResult=null;conflict=null;inFlight=false;$t('teamConflict').hidden=true;$t('teamCursors').replaceChildren();setLobby(true);
  }
  $t('leaveRoom').onclick=leave;$t('newProject').onclick=leave;
  $t('rotateInvite').onclick=async()=>{if(!session?.owner||!confirm('Reset the invite link? Existing participants will have to join again with the new link.'))return;const active=session;try{const {status,data}=await request(API+'/'+active.id+'/rotate',{},active.owner);if(status!==200)throw Error(data.error);if(session!==active)return;active.key=data.editToken;$t('teamInvite').value=inviteUrl(active);storeBackup();closed=false;schedule(10);toast('New invite link created.');}catch(e){toast(e.message||'Unable to reset invite.');}};
  $t('deleteRoom').onclick=async()=>{if(!session?.owner||!confirm('Permanently delete this shared room for everyone? Export a .pln first if you need a backup.'))return;const active=session;try{const {status,data}=await request(API+'/'+active.id+'/delete',{},active.owner);if(status!==200||!data.deleted)throw Error(data.error||'Delete failed');if(session!==active)return;clearTimeout(timer);closed=true;session=null;backup=null;pendingResult=null;conflict=null;inFlight=false;TeamBackup.removeRoom(localStorage,active.id);sourceDraft=null;$t('teamConflict').hidden=true;$t('teamCursors').replaceChildren();setLobby(true);toast('Room deleted.');}catch(e){toast(e.message||'Unable to delete room.');}};
  window.addEventListener('beforeunload',e=>{if(session&&!storeBackup()&&pending()){e.preventDefault();e.returnValue='';}});
  window.addEventListener('storage',e=>{if(lobby.hidden===false&&e.key?.startsWith('planframe.team.draft.v2:'))showResume();});
  setLobby(true);
})();
