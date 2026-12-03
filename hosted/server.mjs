import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {loadVerifiedSession} from './evidence.mjs';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const headers={'cache-control':'no-store','content-security-policy':"default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; object-src 'none'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'",'x-content-type-options':'nosniff','referrer-policy':'no-referrer','permissions-policy':'camera=(), microphone=(), geolocation=()'};
export function createReplayServer({evidenceFile}={}){
 let evidence;try{evidence=loadVerifiedSession(evidenceFile);}catch{evidence=null;}
 const send=(res,status,body,type='application/json; charset=utf-8',head=false)=>{res.writeHead(status,{...headers,'content-type':type});res.end(head?undefined:typeof body==='string'||Buffer.isBuffer(body)?body:JSON.stringify(body));};
 return http.createServer((req,res)=>{
  const head=req.method==='HEAD';if(req.method!=='GET'&&!head)return send(res,405,{error:'Hosted replay is read-only. No native control is available.'});
  let pathname;try{if(req.url.length>2048)throw Error();pathname=new URL(req.url,'http://hosted.invalid').pathname;}catch{return send(res,400,{error:'Invalid request.'});}
  if(pathname==='/healthz')return send(res,evidence?200:503,{status:evidence?'ok':'unavailable',mode:'hosted-replay'},undefined,head);
  if(pathname==='/session.json')return evidence?send(res,200,evidence.raw,undefined,head):send(res,503,{error:'Verified session unavailable'},undefined,head);
  let file;
  if(['/','/authority','/recovery','/receipt','/thesis'].includes(pathname))file='hosted.html';
  else if(['/styles.css','/hosted.css'].includes(pathname))file=pathname.slice(1);
  else if(/^\/dist\/(hosted|components|adapter|model)\.js$/.test(pathname))file=pathname.slice(1);
  else return send(res,404,{error:'No such hosted resource.'},undefined,head);
  const target=path.join(root,'public',file);try{const raw=fs.readFileSync(target);const mime={'.html':'text/html; charset=utf-8','.css':'text/css; charset=utf-8','.js':'text/javascript; charset=utf-8'};send(res,200,raw,mime[path.extname(file)],head);}catch{send(res,404,{error:'Hosted resource unavailable.'},undefined,head);}
 });
}
export function startHosted(){
 const port=Number(process.env.PORT??3000);if(!Number.isInteger(port)||port<1||port>65535)throw Error('Invalid hosted port');
 const server=createReplayServer({evidenceFile:process.env.PATIENTFENCE_EVIDENCE_FILE||undefined});server.listen(port,'0.0.0.0',()=>console.log('PATIENTFENCE_READY mode=hosted-replay port='+port));
 const stop=()=>server.close(()=>process.exit(0));process.on('SIGINT',stop);process.on('SIGTERM',stop);return server;
}
