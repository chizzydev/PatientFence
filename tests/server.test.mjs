import test from 'node:test';import assert from 'node:assert/strict';import {spawn} from 'node:child_process';
test('real local bridge fails closed without native config; rejects cross-origin and arbitrary commands',async()=>{
 const port=45219,origin=`http://127.0.0.1:${port}`;const proc=spawn(process.execPath,['server.mjs'],{cwd:new URL('..',import.meta.url),env:{...process.env,PF_PORT:String(port),PF_NATIVE_CONFIG:'',PF_OPERATOR_CODE:''},windowsHide:true});
 try{await new Promise((resolve,reject)=>{proc.stdout.once('data',resolve);proc.once('error',reject);});
 const state=await (await fetch(origin+'/api/state')).json();assert.equal(state.available,false);assert.equal(state.events.length,0);assert.equal(state.status,undefined);
 const badOrigin=await fetch(origin+'/api/action',{method:'POST',headers:{origin:'https://untrusted.invalid','content-type':'application/json'},body:JSON.stringify({action:'fresh'})});assert.equal(badOrigin.status,403);
 const clinical=await fetch(origin+'/api/action',{method:'POST',headers:{origin,'content-type':'application/json'},body:JSON.stringify({action:'arbitrary-command'})});assert.equal(clinical.status,503);assert.equal((await clinical.json()).error,state.error);
 const fixture=await fetch(origin+'/tests/adapter.test.mjs');assert.equal(fixture.status,404);
 }finally{proc.kill();}
});
