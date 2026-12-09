import test from 'node:test';
import assert from 'node:assert/strict';
import {clinicalText,project} from '../public/dist/adapter.js';
import {loadVerifiedSession} from '../hosted/evidence.mjs';
import {truthReceipt} from '../public/dist/components.js';

test('display terminology preserves pinned clinical evidence and compatibility fields',()=>{
 const {raw,data}=loadVerifiedSession(),before=Buffer.from(raw);
 const snapshot=data.stages.at(-1).snapshot,view=project(snapshot);
 assert.equal(view.receipt,snapshot.receipt);
 assert.equal(view.receipt.cutover.readings[0].requestId,'64677');
 assert.equal(clinicalText('A reading; Readings remain owned.'),'A patient measurement; Patient measurements remain owned.');
 const html=truthReceipt(view);
 assert.match(html,/Patient measurement 64677/);
 assert.doesNotMatch(html,/\breadings?\b/i);
 assert.deepEqual(loadVerifiedSession().raw,before);
});
