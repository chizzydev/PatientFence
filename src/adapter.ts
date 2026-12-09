import type {NativeEvent,NativeSnapshot,Patient,PresentedEvent,ProductView} from './model.js';
// Normalize display prose only; recorded evidence and schema fields stay intact.
export function clinicalText(text:string):string {
 return text.replace(/\breadings?\b/gi,word=>{
  const label=word.toLowerCase()==='readings'?'patient measurements':'patient measurement';
  return /^[A-Z]/.test(word)?label[0].toUpperCase()+label.slice(1):label;
 });
}
const patient=(s:string):Patient|null=>s==='MAYA'||s==='JORDAN'?s:null;
function event(e:NativeEvent):PresentedEvent{
 const owner=e.patient?identName(e.patient):'patient';
 switch(e.type){
 case 'ADMITTED':return {...e,state:'ACTIVE',symbol:'B',title:`Patient measurement ${e.requestId} admitted under ${owner}`,detail:'Patient authority captured at admission.'};
 case 'REVOKED':return {...e,state:'FENCE_CLOSED',symbol:'R',title:'Old authority revoked',detail:'New bindings closed. Prior work keeps its original owner.'};
 case 'ACTIVATED':return {...e,state:'ACTIVE',symbol:'A',title:`${owner} authority activated`,detail:'The new patient selection is durable.'};
 case 'REFUSED':return {...e,state:'REFUSED',symbol:'×',title:'New patient measurement refused',detail:'No patient authority was available for this new patient measurement.'};
 case 'COMMITTED':return {...e,state:e.late?'PRESERVED_PRIOR_AUTHORITY':'COMMITTED',symbol:'✓',title:e.late?`Stored under ${owner}`:`Committed under ${owner}`,detail:e.late?'Admitted before cutover. Its patient never changed.':'Clinical work reconciled with the durable ledger.'};
 case 'RECOVERED_WORK':return {...e,state:'REACQUIRE_REQUIRED',symbol:'!',title:'A new measurement is required',detail:'Interrupted work has no completed patient measurement to restore.'};
 case 'PROCESS_LOST':case 'HAM_RECOVERY_STARTED':return {...e,state:'RECOVERING_PROCESS',symbol:'—',title:'Authority process unavailable',detail:'No patient authority is assumed.'};
 case 'PROCESS_RESTORED':case 'AUTHORITY_UNASSIGNED':case 'REASSIGNMENT_REQUIRED':return {...e,state:'PROCESS_RESTORED_AUTHORITY_UNASSIGNED',symbol:'—',title:'Process restored. Patient unassigned.',detail:'Authenticated reassignment required.'};
 }
}
export function identName(p:Patient):string{return p==='MAYA'?'Maya':'Jordan';}
export function project(raw:NativeSnapshot):ProductView{
 const events=raw.events.map(event);let prior:Patient|null=null;
 for(const e of raw.events)if(e.type==='REVOKED'&&e.patient)prior=e.patient;
 if(raw.recovery&&['UNASSIGNED','REASSIGNED','RESUMED'].includes(raw.recovery.phase))prior=raw.recovery.inflight.patient;
 const common={demo:raw.demo,events,prior,available:raw.available,observedAt:raw.observedAt,error:raw.error,busy:raw.busy,capabilities:raw.capabilities,provenance:raw.provenance,recovery:raw.recovery,receipt:raw.receipt};
 if(!raw.available||!raw.status)return {...common,state:'FAULTED_FAIL_CLOSED',current:null};
 if(!/^\d+$/.test(raw.status.gate)||!/^\d+$/.test(raw.status.session))throw Error('Invalid native authority identifier');
 const gate=BigInt(raw.status.gate),state=Number(gate&3n);const current=patient(raw.status.patient);
 if(state===1&&(!current||raw.status.session==='0'))throw Error('Active gate without native patient/session');
 if(state===0&&(raw.status.patient!=='NONE'||raw.status.session!=='0'))throw Error('Unassigned status contains authority');
 if(state!==0&&state!==1&&state!==2)throw Error('Unknown authority gate');
 return {...common,current:state===1?current:null,state:state===0?'UNASSIGNED':state===2?'FENCE_CLOSED':'ACTIVE',sessionId:raw.status.session,authorityVersion:raw.status.gate,ledger:raw.ledger,witness:raw.witness};
}
