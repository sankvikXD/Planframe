'use strict';
// Each open tab writes its own recovery copy. Never replace another unsynced draft.
const TeamBackup=(()=>{
  const PREFIX='planframe.team.draft.v2:',LEGACY='planframe.team.backup.v1';
  const idOK=s=>typeof s==='string'&&/^[a-f0-9]{32}$/.test(s);
  const tokenOK=s=>typeof s==='string'&&/^[a-f0-9]{64}$/.test(s);
  function key(id,draft){return PREFIX+id+':'+draft;}
  function parse(raw,storageKey){
    try{
      const data=JSON.parse(raw);if(!data||!idOK(data.id)||!tokenOK(data.key)||!Number.isSafeInteger(data.revision))return null;
      const base=TeamCore.normalize(data.base),local=TeamCore.normalize(data.local??data.base);
      return {...data,base,local,storageKey,pending:!TeamCore.eq(base,local),updatedAt:Number(data.updatedAt)||0,owner:tokenOK(data.owner)?data.owner:''};
    }catch{return null;}
  }
  function encode(b){
    const base=TeamCore.normalize(b.base),local=TeamCore.normalize(b.local);
    return JSON.stringify({id:b.id,key:b.key,owner:b.owner||'',name:b.name,revision:b.revision,base,...(!TeamCore.eq(base,local)?{local}:{}),updatedAt:Date.now()});
  }
  function list(storage){
    const records=[];try{for(let i=0;i<storage.length;i++){const k=storage.key(i);if(!k?.startsWith(PREFIX))continue;const record=parse(storage.getItem(k),k);if(record)records.push(record);}}catch{}
    return records.sort((a,b)=>b.updatedAt-a.updatedAt);
  }
  function visible(storage){
    const all=list(storage),seen=new Set();return all.filter(b=>{if(b.pending)return true;if(seen.has(b.id))return false;seen.add(b.id);return true;});
  }
  function pruneSyncedDuplicates(storage,keep,force=false){
    const seen=new Set();
    if(keep){const item=parse(storage.getItem(keep),keep);if(item&&!item.pending)seen.add(item.id);}
    for(const b of list(storage)){if(b.pending||b.storageKey===keep)continue;if(seen.has(b.id)){if(force||Date.now()-b.updatedAt>600000){try{storage.removeItem(b.storageKey);}catch{}}}else seen.add(b.id);}
  }
  function save(storage,draftId,b){
    try{
      const storageKey=key(b.id,draftId),value=encode(b);
      try{storage.setItem(storageKey,value);}catch{
        pruneSyncedDuplicates(storage,storageKey,true);storage.setItem(storageKey,value);
      }
      pruneSyncedDuplicates(storage,storageKey);
      return parse(value,storageKey);
    }catch{return null;}
  }
  function migrate(storage,draftId){
    try{const b=parse(storage.getItem(LEGACY),LEGACY);if(!b)return null;const saved=save(storage,'legacy-'+draftId,b);if(saved)storage.removeItem(LEGACY);return saved;}catch{return null;}
  }
  function retire(storage,record){
    // Retire only the exact old recovery copy after its data is synced (or the owner discarded it).
    if(!record?.storageKey||!record.storageKey.startsWith(PREFIX))return;
    try{const current=parse(storage.getItem(record.storageKey),record.storageKey);
      if(current&&current.updatedAt===record.updatedAt&&current.revision===record.revision&&TeamCore.eq(current.local,record.local)&&TeamCore.eq(current.base,record.base))storage.removeItem(record.storageKey);
    }catch{}
  }
  function removeRoom(storage,id){
    for(const b of list(storage).filter(x=>x.id===id)){try{storage.removeItem(b.storageKey);}catch{}}
  }
  return {list,visible,save,migrate,retire,removeRoom};
})();
if(typeof module!=='undefined'&&module.exports)module.exports=TeamBackup;
