import fs from 'node:fs';
import crypto from 'node:crypto';
import {SESSION_SHA256} from './session-digest.mjs';
export {SESSION_SHA256};
export function deepFreeze(value){if(value&&typeof value==='object'){Object.freeze(value);for(const child of Object.values(value))deepFreeze(child);}return value;}
export function loadVerifiedSession(file=new URL('../data/verified-qnx-session.json',import.meta.url)){
 const raw=fs.readFileSync(file);if(crypto.createHash('sha256').update(raw).digest('hex')!==SESSION_SHA256)throw Error('Verified session unavailable');
 const data=JSON.parse(raw);if(data.schemaVersion!==1||data.mode!=='hosted-replay'||data.sessionId!=='8582b068-a0e0-435a-a661-0ae7424e6a69'||data.ledger?.records!==24||data.stages?.length!==14)throw Error('Verified session unavailable');
 if(data.stages[7]?.snapshot?.receipt?.cutover?.readings?.map(r=>r.requestId).join(',')!=='64677,64678,64679'||data.stages[9]?.snapshot?.status?.patient!=='NONE'||data.stages[13]?.snapshot?.receipt?.verified!==true)throw Error('Verified session unavailable');
 return {raw,data:deepFreeze(data)};
}
