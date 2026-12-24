// Bundle team-core.js before this file. No public project listing; edit/owner keys are hashed at rest.
const WEB_ORIGIN='https://sankvikxd.github.io', TEAM_URL=WEB_ORIGIN+'/Planframe/team/', OLD_REDIRECT=WEB_ORIGIN+'/Planframe/';
const SESSION_TTL=18000, MAX_ROOMS=250, MAX_BODY=TeamCore.MAX_BYTES*2+16000;
const hex=b=>Array.from(new Uint8Array(b),x=>x.toString(16).padStart(2,'0')).join('');
const random=n=>hex(crypto.getRandomValues(new Uint8Array(n)));
const hash=async s=>hex(await crypto.subtle.digest('SHA-256',new TextEncoder().encode(s)));
const idOK=s=>typeof s==='string'&&/^[a-f0-9]{32}$/.test(s);
const tokenOK=s=>typeof s==='string'&&/^[a-f0-9]{64}$/.test(s);
function headers(origin){return {'content-type':'application/json; charset=utf-8','cache-control':'no-store','x-content-type-options':'nosniff','referrer-policy':'no-referrer','vary':'Origin',...(origin===WEB_ORIGIN?{'access-control-allow-origin':origin,'access-control-allow-headers':'Content-Type, Authorization','access-control-allow-methods':'POST, OPTIONS','access-control-max-age':'600'}:{})};}
function response(data,code,origin){return new Response(JSON.stringify(data),{status:code,headers:headers(origin)});}
async function body(request){
  if(!(request.headers.get('content-type')||'').toLowerCase().startsWith('application/json'))throw Error('JSON body required');
  if(Number(request.headers.get('content-length'))>MAX_BODY)throw Error('Request too large');
  const reader=request.body?.getReader();if(!reader)throw Error('Missing request body');
  const chunks=[];let size=0;
  for(;;){const {done,value}=await reader.read();if(done)break;size+=value.byteLength;if(size>MAX_BODY){await reader.cancel();throw Error('Request too large');}chunks.push(value);}
  const bytes=new Uint8Array(size);let offset=0;for(const c of chunks){bytes.set(c,offset);offset+=c.byteLength;}
  const result=JSON.parse(new TextDecoder().decode(bytes));if(!result||typeof result!=='object'||Array.isArray(result))throw Error('Invalid request');return result;
}
async function auth(request){const value=request.headers.get('authorization')||'';const token=value.startsWith('Bearer ')?value.slice(7):'';return tokenOK(token)?hash(token):null;}
const missing=origin=>response({error:'Room or invitation not found'},404,origin);
async function getRoom(db,id,key){return db.prepare('SELECT id,editor_hash,owner_hash,revision,project FROM rooms WHERE id=? AND (editor_hash=? OR owner_hash=?)').bind(id,key,key).first();}
function snapshot(row){return {revision:row.revision,project:JSON.parse(row.project)};}
async function presence(db,id,data,now){
  if(!idOK(data.clientId))return [];
  const name=typeof data.name==='string'?(data.name.trim().slice(0,32)||'Guest'):'Guest';
  const position=data.cursor,valid=position&&Number.isFinite(position.x)&&Number.isFinite(position.y)&&Math.abs(position.x)<=1e7&&Math.abs(position.y)<=1e7;
  await db.batch([
    db.prepare('DELETE FROM presence WHERE room_id=? AND seen_at<?').bind(id,now-SESSION_TTL),
    db.prepare('INSERT INTO presence(room_id,client_id,name,x,y,seen_at) SELECT ?,?,?,?,?,? WHERE (SELECT COUNT(*) FROM presence WHERE room_id=?)<32 OR EXISTS(SELECT 1 FROM presence WHERE room_id=? AND client_id=?) ON CONFLICT(room_id,client_id) DO UPDATE SET name=excluded.name,x=excluded.x,y=excluded.y,seen_at=excluded.seen_at WHERE presence.seen_at<? OR presence.name IS NOT excluded.name OR presence.x IS NOT excluded.x OR presence.y IS NOT excluded.y').bind(id,data.clientId,name,valid?position.x:null,valid?position.y:null,now,id,id,data.clientId,now-6000)
  ]);
  const rows=await db.prepare('SELECT client_id AS id,name,x,y FROM presence WHERE room_id=? AND seen_at>=? ORDER BY client_id LIMIT 32').bind(id,now-SESSION_TTL).all();
  return rows.results;
}
async function createRoom(db,data,origin){
  const title=typeof data.title==='string'?data.title.trim().slice(0,90):'Untitled project';
  const project=TeamCore.empty(title||'Untitled project'),id=random(16),editToken=random(32),ownerToken=random(32),now=Date.now();
  const result=await db.prepare('INSERT INTO rooms(id,editor_hash,owner_hash,revision,project,created_at,updated_at) SELECT ?,?,?,0,?,?,? WHERE (SELECT COUNT(*) FROM rooms)<?').bind(id,await hash(editToken),await hash(ownerToken),JSON.stringify(project),now,now,MAX_ROOMS).run();
  if(!result.meta.changes)return response({error:'Team beta room limit reached.'},503,origin);
  return response({id,editToken,ownerToken,revision:0,project},201,origin);
}
async function sync(db,id,key,data,origin){
  let row=await getRoom(db,id,key);if(!row)return missing(origin);
  const hasChanges=data.base!==undefined||data.local!==undefined;
  let base,local;
  if(hasChanges){base=TeamCore.normalize(data.base);local=TeamCore.normalize(data.local);}
  if(hasChanges&&!TeamCore.eq(base,local)){
    let finished=false;
    for(let attempt=0;attempt<5;attempt++){
      const remote=TeamCore.normalize(JSON.parse(row.project)),merged=TeamCore.merge(base,local,remote);
      if(!merged.ok)return response({error:'conflict',conflicts:merged.conflicts,...snapshot(row)},409,origin);
      if(TeamCore.eq(remote,merged.project)){finished=true;break;}
      const encoded=JSON.stringify(merged.project);
      const result=await db.prepare('UPDATE rooms SET project=?,revision=revision+1,updated_at=? WHERE id=? AND revision=? AND (editor_hash=? OR owner_hash=?)').bind(encoded,Date.now(),id,row.revision,key,key).run();
      if(result.meta.changes){row={...row,project:encoded,revision:row.revision+1};finished=true;break;}
      row=await getRoom(db,id,key);if(!row)return missing(origin);
    }
    if(!finished)return response({error:'Room is busy; retry shortly.'},503,origin);
  }
  const peers=await presence(db,id,data,Date.now());
  const output={revision:row.revision,peers};
  if(hasChanges||data.revision!==row.revision)output.project=JSON.parse(row.project);
  return response(output,200,origin);
}
export default {async fetch(request,env){
  const url=new URL(request.url),origin=request.headers.get('origin')||'';
  if(url.pathname==='/'||url.pathname==='/index.html')return Response.redirect(OLD_REDIRECT,302);
  if(url.pathname==='/team'||url.pathname==='/team/')return Response.redirect(TEAM_URL,302);
  if(!url.pathname.startsWith('/api/'))return new Response('Not found',{status:404});
  if(origin!==WEB_ORIGIN)return response({error:'Use the official Planframe Team client.'},403,origin);
  if(request.method==='OPTIONS')return new Response(null,{status:204,headers:headers(origin)});
  if(request.method!=='POST')return response({error:'POST required'},405,origin);
  if(!env.DB)return response({error:'Team storage unavailable'},503,origin);
  try{
    const data=await body(request);
    if(url.pathname==='/api/rooms')return await createRoom(env.DB,data,origin);
    const match=url.pathname.match(/^\/api\/rooms\/([a-f0-9]{32})\/(sync|rotate|delete)$/);
    if(!match)return response({error:'Not found'},404,origin);
    const [,id,action]=match,key=await auth(request);if(!key)return missing(origin);
    if(action==='sync')return await sync(env.DB,id,key,data,origin);
    const row=await getRoom(env.DB,id,key);if(!row||row.owner_hash!==key)return missing(origin);
    if(action==='rotate'){const editToken=random(32);const changed=await env.DB.prepare('UPDATE rooms SET editor_hash=?,updated_at=? WHERE id=? AND owner_hash=?').bind(await hash(editToken),Date.now(),id,key).run();if(!changed.meta.changes)return missing(origin);return response({editToken},200,origin);}
    if(action==='delete'){await env.DB.batch([env.DB.prepare('DELETE FROM presence WHERE room_id=? AND EXISTS(SELECT 1 FROM rooms WHERE id=? AND owner_hash=?)').bind(id,id,key),env.DB.prepare('DELETE FROM rooms WHERE id=? AND owner_hash=?').bind(id,key)]);return response({deleted:true},200,origin);}
    return response({error:'Not found'},404,origin);
  }catch(e){if(e instanceof SyntaxError||e instanceof Error&&/Invalid|Missing|JSON body|Circular|limit|too large|conflicting/i.test(e.message))return response({error:'Invalid project or request'},400,origin);return response({error:'Team is temporarily unavailable'},503,origin);}
}};
