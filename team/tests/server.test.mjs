import assert from 'node:assert/strict';
import fs from 'node:fs';
import {DatabaseSync} from 'node:sqlite';
import {randomBytes} from 'node:crypto';
const sql=new DatabaseSync(':memory:');
sql.exec('PRAGMA foreign_keys=ON');
for(const f of fs.readdirSync('team/server/drizzle').sort())sql.exec(fs.readFileSync('team/server/drizzle/'+f,'utf8'));
class Statement {
  constructor(query,args=[]){this.query=query;this.args=args;}
  bind(...args){return new Statement(this.query,args);}
  async first(){return sql.prepare(this.query).get(...this.args)??null;}
  async all(){return {results:sql.prepare(this.query).all(...this.args)};}
  async run(){return {meta:{changes:Number(sql.prepare(this.query).run(...this.args).changes)}};}
}
const DB={prepare:q=>new Statement(q),async batch(list){
  sql.exec('BEGIN');try{const results=[];for(const stmt of list)results.push(await stmt.run());sql.exec('COMMIT');return results;}catch(e){sql.exec('ROLLBACK');throw e;}
}};
const source=fs.readFileSync('docs/team/team-core.js','utf8')+'\n'+fs.readFileSync('team/server/worker.js','utf8');
const {default:worker}=await import('data:text/javascript;base64,'+Buffer.from(source).toString('base64'));
const origin='https://sankvikxd.github.io',root='https://example.test';
async function req(path,data,key,changeOrigin=origin){
  const res=await worker.fetch(new Request(root+path,{method:'POST',headers:{Origin:changeOrigin,'Content-Type':'application/json',...(key?{Authorization:'Bearer '+key}:{})},body:JSON.stringify(data)}),{DB});
  if(changeOrigin===origin)assert.equal(res.headers.get('access-control-allow-origin'),origin);
  return [res.status,await res.json()];
}
const node=(id,title)=>({id,title,note:'',x:0,y:0,status:'todo'});
const id=()=>randomBytes(16).toString('hex');
let [code,room]=await req('/api/rooms',{title:'QA'});
assert.equal(code,201);
const path='/api/rooms/'+room.id,owner=room.ownerToken;let key=room.editToken;
const records=sql.prepare('SELECT editor_hash,owner_hash FROM rooms').get();
assert.notEqual(records.editor_hash,key);assert.notEqual(records.owner_hash,owner);
assert.equal(records.editor_hash.length,64);
const a=id(),b=id(),base=room.project;
const sync=(client,rev,old,local)=>req(path+'/sync',{clientId:client,name:client===a?'A':'B',revision:rev,cursor:{x:1,y:2},...(old?{base:old,local}:{})},key);
assert.equal((await req(path+'/sync',{clientId:a,revision:-1},'0'.repeat(64)))[0],404);
assert.equal((await req(path+'/sync',{clientId:a,revision:-1},key,'https://different.example'))[0],403);
let [s0,r0]=await sync(a,-1);assert.equal(s0,200);assert.deepEqual(r0.project,base);
const p1=structuredClone(base),p2=structuredClone(base);p1.nodes.push(node('a','Start A'));p2.nodes.push(node('b','Start B'));
let [s1,r1]=await sync(a,0,base,p1);assert.equal(s1,200);assert.equal(r1.revision,1);
// B remained disconnected while A wrote. Its stale offline work merges upon reconnection.
let [s2,r2]=await sync(b,0,base,p2);assert.equal(s2,200);assert.equal(r2.revision,2);assert.deepEqual(r2.project.nodes.map(n=>n.id),['a','b']);assert.equal(r2.peers.length,2);
// Simulate a lost response: retry the exact same pending change; no duplicate, no extra revision.
let [s3,r3]=await sync(b,0,base,p2);assert.equal(s3,200);assert.equal(r3.revision,2);assert.equal(r3.project.nodes.length,2);
const common=r3.project,pa=structuredClone(common),pb=structuredClone(common);pa.nodes[0].title='A edited';pb.nodes[0].note='B edited';
let [s4,r4]=await sync(a,2,common,pa);assert.equal(s4,200);
let [s5,r5]=await sync(b,2,common,pb);assert.equal(s5,200);assert.equal(r5.project.nodes[0].title,'A edited');assert.equal(r5.project.nodes[0].note,'B edited');
const same=r5.project,ca=structuredClone(same),cb=structuredClone(same);ca.nodes[0].title='A competing';cb.nodes[0].title='B competing';
let [s6,r6]=await sync(a,r5.revision,same,ca);assert.equal(s6,200);
let [s7,r7]=await sync(b,r5.revision,same,cb);assert.equal(s7,409);assert.equal(r7.project.nodes[0].title,'A competing');
assert.equal((await req(path+'/rotate',{},key))[0],404);
let [rot,keys]=await req(path+'/rotate',{},owner);assert.equal(rot,200);assert.equal((await sync(a,-1))[0],404);key=keys.editToken;
assert.equal((await sync(a,-1))[0],200);
assert.equal((await req(path+'/delete',{},key))[0],404);
assert.equal((await req(path+'/delete',{},owner))[0],200);
assert.equal((await sync(a,-1))[0],404);assert.equal(sql.prepare('SELECT COUNT(*) AS n FROM rooms').get().n,0);
assert.equal(sql.prepare('SELECT COUNT(*) AS n FROM presence').get().n,0);
console.log('PASS: SQLite-backed Worker integration: auth & CORS, 2 participants, stale/offline merge, duplicate retry, disjoint edits, conflict refusal, owner-only rotation and deletion.');
