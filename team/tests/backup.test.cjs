const assert=require('node:assert/strict');
global.TeamCore=require('../../docs/team/team-core.js');
const B=require('../../docs/team/team-backup.js');
class Storage{constructor(){this.map=new Map();this.fail=false}get length(){return this.map.size}key(i){return [...this.map.keys()][i]??null}getItem(k){return this.map.get(k)??null}setItem(k,v){if(this.fail)throw Error('quota');this.map.set(k,v)}removeItem(k){this.map.delete(k)}}
const storage=new Storage(),id='1'.repeat(32),key='a'.repeat(64),owner='b'.repeat(64);
const base=TeamCore.empty('Shared'),a=TeamCore.clone(base),b=TeamCore.clone(base);a.title='Unsynced A';b.title='Unsynced B';
const record={id,key,owner,name:'Owner',revision:2,base,local:a};
storage.setItem('planframe.team.backup.v1',JSON.stringify(record));
const legacy=B.migrate(storage,'migrate');assert(legacy.pending);assert.equal(storage.getItem('planframe.team.backup.v1'),null);
const first=B.save(storage,'tab-one',record),second=B.save(storage,'tab-two',{...record,local:b});assert(first.pending&&second.pending);
assert.equal(B.visible(storage).filter(x=>x.pending).length,3);
const synced=B.save(storage,'tab-one',{...record,base:a,local:a,revision:3});assert(!synced.pending);
B.retire(storage,legacy);assert.equal(B.visible(storage).filter(x=>x.pending).length,1);assert.equal(B.visible(storage).find(x=>x.pending).local.title,'Unsynced B');
storage.fail=true;assert.equal(B.save(storage,'new-draft',record),null);assert(B.visible(storage).find(x=>x.pending));storage.fail=false;
B.removeRoom(storage,id);assert.equal(B.list(storage).length,0);
console.log('PASS: legacy migration, independent tab drafts, safe retirement, quota failure and room cleanup.');
