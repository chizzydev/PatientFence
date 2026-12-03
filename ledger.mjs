import {createHash} from 'node:crypto';
export function crc32(bytes){let c=0xffffffff;for(const v of bytes){c^=v;for(let i=0;i<8;i++)c=(c>>>1)^((c&1)?0xedb88320:0);}return (c^0xffffffff)>>>0;}
export function readLedger(data){
 if(!data.length||data.length%160)throw Error('Ledger missing or torn; no durable outcome may be displayed.');
 const rows=[],entries=new Map();let prior=0,selection=null,epoch=0;
 for(let pos=0;pos<data.length;pos+=160){
  const b=data.subarray(pos,pos+160),u32=n=>b.readUInt32LE(n),u64=n=>b.readBigUInt64LE(n).toString();
  if(b.subarray(0,8).toString()!=='PF4R21LG'||u32(8)!==1||u32(12)!==160||BigInt(u64(16))!==BigInt(pos/160+1)||u32(144)!==prior||u32(148)!==crc32(b.subarray(0,148))||u32(152)!==((u32(148)^0xffffffff)>>>0)||u32(156)!==0x52323121)throw Error('Ledger chain/format/CRC verification failed.');
  prior=u32(148);const r={sequence:Number(u64(16)),kind:u32(24),flags:u32(28),epoch:u32(32),requestId:u64(48),acquisitionId:u64(56),sessionId:u64(64),payloadHash:u64(72),patient:b.subarray(80,112).toString().split('\0')[0],measurement:b.subarray(112,144).toString('hex')};epoch=Math.max(epoch,r.epoch);
  if(r.kind===2)selection=null;
  if(r.kind===3){if(!['MAYA','JORDAN'].includes(r.patient))throw Error('Unsupported patient identity; projection refused.');selection=r;}
  if(r.kind===4){if(u32(36)!==3||entries.has(r.requestId)||!selection||selection.patient!==r.patient||selection.sessionId!==r.sessionId||BigInt(r.sessionId)>>32n!==BigInt(r.epoch))throw Error('Ledger admission identity verification failed.');entries.set(r.requestId,{...r,outcome:'IN_PROGRESS'});}
  if([5,6,8,9].includes(r.kind)){
   const old=entries.get(r.requestId);if(!old)throw Error('Ledger outcome without admission.');
   if(r.kind!==9&&['patient','sessionId','acquisitionId','payloadHash','measurement'].some(k=>r[k]!==old[k]))throw Error('Ledger work owner or payload changed.');
   if(r.kind===5){if(old.outcome!=='IN_PROGRESS'||!selection||Boolean(r.flags&1)!==(r.sessionId!==selection.sessionId))throw Error('Invalid commit or preservation flag.');old.outcome='COMMITTED';}
   if(r.kind===6){if(old.outcome!=='IN_PROGRESS'||r.epoch<=old.epoch)throw Error('Invalid reacquisition outcome.');old.outcome='REACQUIRE_REQUIRED';}
  }
  if([4,5,6,8,9].includes(r.kind)){let h=1469598103934665603n;for(const n of b.subarray(112,144))h=BigInt.asUintN(64,(h^BigInt(n))*1099511628211n);if((h||1n).toString()!==r.payloadHash)throw Error('Measurement hash verification failed.');}
  rows.push(r);
 }
 return {rows,entries,summary:{integrity:true,records:rows.length,epoch,sha256:createHash('sha256').update(data).digest('hex')}};
}
