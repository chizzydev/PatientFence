import test from 'node:test';import assert from 'node:assert/strict';
import {assignmentContext,authoritySpine} from '../public/dist/components.js';import {project} from '../public/dist/adapter.js';
const raw={available:true,status:{gate:'0',patient:'NONE',session:'0',lockFree:true},events:[],capabilities:{controlledClosedWindow:true,hamFeed:true,truthReceipt:false},recovery:{phase:'UNASSIGNED',primaryPid:'123',committed:[],inflight:{patient:'JORDAN',requestId:'187',outcome:'REACQUIRE_REQUIRED'}}};
test('proposed Maya assignment is not confirmed authority; unavailable and mismatched native sessions cannot confirm it',()=>{
 const v=project(raw);assert.equal(v.current,null);assert.match(assignmentContext(v),/Selected patient:.*Maya Chen/);assert.match(assignmentContext(v),/Previous authority:.*Jordan Reyes/);assert.doesNotMatch(assignmentContext(v),/confirmed by QNX/);
 const r={...raw,recovery:{...raw.recovery,phase:'REASSIGNED',reassignment:{patient:'MAYA',sessionId:'12884901889'}}};assert.doesNotMatch(assignmentContext(project(r)),/confirmed by QNX/);
 const active={...r,status:{gate:'5',patient:'MAYA',session:'12884901889',lockFree:true}};assert.match(assignmentContext(project(active)),/New assignment confirmed by QNX/);assert.equal(assignmentContext(project({...active,available:false})), '');assert.doesNotMatch(assignmentContext(project({...active,status:{...active.status,session:'12884901890'}})),/confirmed by QNX/);
});
test('unobserved timeline marks remain noninteractive; only actual evidence gets accessible controls',()=>{
 const empty=authoritySpine(project(raw));assert.doesNotMatch(empty,/class="evidence-point"/);
 const v=project({...raw,events:[{id:'admitted184',type:'ADMITTED',requestId:'184',patient:'MAYA',source:'QNX_DEVCTL',observedAt:'fixture',proofRefs:['isolated unit data']}]});const html=authoritySpine(v);assert.match(html,/class="evidence-point"[^>]*data-proof="admitted184"/);assert.match(html,/<span class="node-mark">B184<\/span>/);assert.doesNotMatch(html,/aria-label=/);assert.match(html,/aria-controls="proof" aria-expanded="false"/);
});
