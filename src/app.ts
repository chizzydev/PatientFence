import {project} from './adapter.js';import {identityRail,authoritySpine,truthStrip,proofContent,recoveryRoom,truthReceipt} from './components.js';import type {NativeSnapshot,ProductView} from './model.js';
const $=<T extends HTMLElement=HTMLElement>(id:string)=>document.getElementById(id) as T;
let view:ProductView|undefined;let csrf='';let busy=false;let proofId:string|null=null;let lastProofTrigger:HTMLElement|null=null;
const unavailable=(error:string):NativeSnapshot=>({available:false,error,events:[],capabilities:{controlledClosedWindow:false,hamFeed:false,truthReceipt:false}});
async function api(route:string,options:RequestInit={}):Promise<NativeSnapshot&{csrf?:string;error?:string}>{const response=await fetch(route,{...options,credentials:'same-origin',cache:'no-store',headers:{'content-type':'application/json','x-pf-csrf':csrf,...options.headers}});const data=await response.json();if(!response.ok)throw Error(data.error??'Native evidence could not be obtained.');return data;}
function next(v:ProductView):[string,string,string]{
 if(!v.available)return ['','Authority unavailable','No native authority is assumed. Reconnect the authenticated host session.'];
 if(v.recovery&&location.hash==='#recovery'){
  if(v.recovery.phase==='UNASSIGNED'&&v.state==='UNASSIGNED')return ['assign','Establish Maya authority','Maya is the operator’s new assignment. QNX registrar confirmation is required.'];
  if(v.recovery.phase==='RESUMED'&&v.current==='MAYA')return ['recovery-more','Admit another Maya patient measurement','Continue with new native-backed work under the confirmed patient authority.'];
  if(v.recovery.phase==='REASSIGNED')return ['recovery-fresh','Admit a fresh Maya patient measurement','Native registrar reassignment is confirmed. A new patient measurement may now be admitted.'];
  return ['',v.current?`${v.current==='MAYA'?'Maya':'Jordan'} authority active`:v.state==='UNASSIGNED'?'Patient authority unassigned':'Recovery evidence unverified','Process availability and patient authority remain separate.'];
 }
 if(v.recovery)return ['',v.current?`${v.current==='MAYA'?'Maya':'Jordan'} authority active`:'Patient authority unassigned','This cutover is a verified session record. Recovery observations are separate below.'];
 if(v.state==='UNASSIGNED')return ['assign','Assign Maya','Native registrar establishes the first patient authority.'];
 const admitted=v.events.some(e=>e.type==='ADMITTED'&&e.requestId===v.demo?.oldRequest),refused=v.events.some(e=>e.type==='REFUSED'&&e.requestId===v.demo?.refusedRequest),late=v.events.some(e=>e.type==='COMMITTED'&&e.requestId===v.demo?.oldRequest);
 if(v.state==='FENCE_CLOSED')return refused?['activate','Allow durable activation','Release the native proof gate. Activation still requires QNX confirmation.']:['refuse','Attempt transition-window patient measurement','Try fresh admission while neither patient has authority.'];
 if(v.current==='MAYA'&&!admitted)return ['begin','Begin Maya patient measurement','The native meter captures Maya authority before the boundary closes.'];
 if(v.current==='MAYA'&&admitted)return ['cutover','Revoke Maya authority','Request Jordan. Revocation closes old admissions before durability completes.'];
 if(v.current==='JORDAN'&&!late)return ['late','Complete Maya’s earlier patient measurement','This work already owns Maya authority. It does not become Jordan’s.'];
 if(v.current==='JORDAN'&&!v.events.some(e=>e.type==='COMMITTED'&&e.requestId===v.demo?.freshRequest))return ['fresh','Create Jordan patient measurement','New work may bind to Jordan only after native activation.'];
 return ['','Jordan authority active','Current patient and each work owner remain independently visible.'];
}
function renderConnection(v:ProductView){
 $('connection').textContent=v.provenance&&v.available?`${location.hash==='#recovery'?'QNX PROCESS':'NATIVE AUTHORITY'} · PID ${v.provenance.nativePid} · EPOCH ${v.provenance.epoch} ${location.hash==='#recovery'?'· native runtime':'| gate + ledger + witness'}`:`${location.hash==='#recovery'?'QNX process unverified':'Native authority unavailable'} · ${v.error??'No verified native session'}`;
}
function present(raw:NativeSnapshot){
 const focusId=(document.activeElement as HTMLElement|null)?.closest<HTMLElement>('[data-proof]')?.id;
 if(proofId&&view?.demo?.id!==raw.demo?.id)closeProof();
 view=project(raw);const v=view;const [action,label,context]=next(v);
 $('identity').innerHTML=identityRail(v);$('spine').innerHTML=authoritySpine(v);$('truth').innerHTML=truthStrip(v);$('recovery-view').innerHTML=recoveryRoom(v);$('receipt-view').innerHTML=truthReceipt(v);$('room').dataset.state=v.state.toLowerCase();
 renderConnection(v);
 $('moment-kicker').textContent=v.state==='FENCE_CLOSED'?'Native revocation observed / Fence closed':'Execution-time patient authority';
 $('moment-title').textContent=v.state==='FENCE_CLOSED'?'Between patients. No new bindings.':v.current==='JORDAN'&&v.events.some(e=>e.state==='PRESERVED_PRIOR_AUTHORITY')?`Jordan is current. Maya still owns patient measurement ${v.demo?.oldRequest??'—'}.`:v.current?`${v.current==='MAYA'?'Maya':'Jordan'} has patient authority.`:v.available?'No patient assigned.':'No native connection. No authority assumed.';
 $('moment-detail').textContent=v.state==='FENCE_CLOSED'?'Old admissions are closed. Jordan cannot receive work until durable activation.':v.recovery?'The boundary below records the actual cutover in this session; the rail shows current native authority.':'The patient may change. A patient measurement’s admitted owner does not.';
 $('primary-action').textContent=busy?'Sending native request':label;$<HTMLButtonElement>('primary-action').disabled=busy||!action;$('primary-action').dataset.action=action;$('action-context').textContent=context;
 $('provenance-detail').textContent=v.provenance?`${v.provenance.vmName}. Observed at ${v.observedAt} (host observation, not a native event timestamp). Current PID ${v.provenance.nativePid}; epoch ${v.provenance.epoch}. Raw proof: ${v.provenance.commandProofRef}.`:'No current native authority has been verified.';
 $('controlled-note').textContent=v.capabilities.controlledClosedWindow?'The pre-existing native C1 gate makes the revocation-to-activation interval observable. It is a controlled proof, not a normal clinical delay.':'No native closed-window evidence is available.';
 $<HTMLButtonElement>('print-receipt').disabled=!v.receipt?.verified;
 if(proofId){const e=v.events.find(e=>e.id===proofId);if(e)$('proof-content').innerHTML=proofContent(e,v);else closeProof();}
 syncProofSelection();if(focusId)document.getElementById(focusId)?.focus({preventScroll:true});
}
function syncProofSelection(){
 document.querySelectorAll('.causal-node').forEach(n=>n.classList.remove('is-selected'));
 document.querySelectorAll<HTMLElement>('[data-proof]').forEach(t=>{const selected=t.dataset.proof===proofId;t.setAttribute('aria-controls','proof');t.setAttribute('aria-expanded',String(selected));t.classList.toggle('is-selected',selected);if(selected)t.closest('.causal-node')?.classList.add('is-selected');});
 $('proof').dataset.evidenceId=proofId??'';
 const pane=$('proof');pane.classList.remove('proof-at-start');pane.style.removeProperty('--proof-width');
 if(proofId&&window.innerWidth>850){const selected=document.querySelector<HTMLElement>('.causal-node.is-selected .node-mark');if(selected){const point=selected.getBoundingClientRect(),box=pane.getBoundingClientRect(),main=document.querySelector<HTMLElement>('.clinical-main')!.getBoundingClientRect();if(point.right>box.left&&point.left<box.right){pane.style.setProperty('--proof-left',`${main.left}px`);pane.style.setProperty('--proof-width',`${Math.min(480,Math.max(320,point.left-main.left-18))}px`);pane.classList.add('proof-at-start');}}}
}
function closeProof(){const id=proofId;proofId=null;$('proof').hidden=true;$('room').classList.remove('proof-active');syncProofSelection();const target=lastProofTrigger?.id?document.getElementById(lastProofTrigger.id):null;if(target)target.focus();else if(lastProofTrigger?.isConnected)lastProofTrigger.focus();else if(id)document.querySelector<HTMLElement>(`[data-proof="${CSS.escape(id)}"]`)?.focus();}

async function refresh(){try{present(await api('/api/state'));}catch(error){present(unavailable((error as Error).message));}}
function setRoute(){const route=location.hash.slice(1)||'thesis',active=['authority','recovery','receipt'].includes(route)?route:'thesis';$('thesis').hidden=active!=='thesis';$('room').hidden=active==='thesis';$('authority-view').hidden=active!=='authority';$('recovery-view').hidden=active!=='recovery';$('receipt-view').hidden=active!=='receipt';$('session-controls').hidden=active==='receipt';$('receipt-controls').hidden=active!=='receipt';$('room').dataset.experience=active;
 $('experience-label').textContent=active==='authority'?'Authority Room / Execution-time boundary':active==='recovery'?'Recovery Room / Two separate truths':'Truth Receipt / Native session record';$('experience-title').textContent=active==='authority'?'The boundary holds.':active==='recovery'?'Availability is not authority.':'A record that does not lie.';
 document.querySelectorAll<HTMLAnchorElement>('.masthead nav a').forEach(a=>{if(a.hash==='#'+active)a.setAttribute('aria-current','page');else a.removeAttribute('aria-current');});if(proofId)closeProof();if(view)renderConnection(view);return active;
}
async function route(){if(setRoute()==='thesis')return;try{if(!csrf){const raw=await api('/api/session',{method:'POST',body:'{}'});csrf=raw.csrf??'';present(raw);}else await refresh();}catch(e){present(unavailable((e as Error).message));}}
$('enter').onclick=()=>{location.hash='authority';};window.addEventListener('hashchange',route);void route();
document.addEventListener('click',e=>{const trigger=(e.target as HTMLElement).closest<HTMLElement>('[data-proof]');if(!trigger||!view)return;const event=view.events.find(x=>x.id===trigger.dataset.proof);if(!event)return;if(proofId===event.id){closeProof();return;}lastProofTrigger=trigger;proofId=event.id;$('proof-content').innerHTML=proofContent(event,view);$('proof').hidden=false;$('room').classList.add('proof-active');syncProofSelection();$('close-proof').focus();});
$('close-proof').onclick=closeProof;document.addEventListener('keydown',e=>{if(e.key==='Escape'&&proofId)closeProof();});$('refresh').onclick=()=>void refresh();$('print-receipt').onclick=()=>window.print();
$('primary-action').onclick=async()=>{const action=$('primary-action').dataset.action;if(!action||busy)return;busy=true;$<HTMLButtonElement>('primary-action').disabled=true;$('primary-action').textContent='Sending native request';$('operation-error').hidden=true;try{present(await api('/api/action',{method:'POST',body:JSON.stringify({action})}));}catch(e){$('operation-error').textContent=(e as Error).message;$('operation-error').hidden=false;}finally{busy=false;await refresh();}};
setInterval(()=>{if(location.hash!=='#thesis'&&location.hash&&!busy)void refresh();},3500);
