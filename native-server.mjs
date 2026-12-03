import http from 'node:http';import fs from 'node:fs';import path from 'node:path';import crypto from 'node:crypto';import {fileURLToPath} from 'node:url';import {NativeTransport} from './native.mjs';
import {serveHostControl} from './host-control.mjs';
const root=path.dirname(fileURLToPath(import.meta.url)),port=Number(process.env.PF_PORT??45131),origin=`http://127.0.0.1:${port}`;
if(!Number.isInteger(port)||port<1024||port>65535)throw Error('Invalid local bridge port');
let native=null,configurationError='No approved native derivative is connected. SDK / VM location is required.';
if(process.env.PF_NATIVE_CONFIG){try{native=new NativeTransport(JSON.parse(fs.readFileSync(process.env.PF_NATIVE_CONFIG,'utf8')));}catch(e){configurationError=e.message;}}
let session=null,csrf=null,expiry=0;
const caps={controlledClosedWindow:false,hamFeed:false,truthReceipt:false};
const absent=error=>({available:false,error,events:[],capabilities:caps});
const headers={'cache-control':'no-store','content-security-policy':"default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'",'x-content-type-options':'nosniff','referrer-policy':'no-referrer'};
const send=(res,status,data,extra={})=>{res.writeHead(status,{...headers,'content-type':'application/json; charset=utf-8',...extra});res.end(JSON.stringify(data));};
const equal=(a,b)=>typeof a==='string'&&typeof b==='string'&&a.length===b.length&&crypto.timingSafeEqual(Buffer.from(a),Buffer.from(b));
async function body(req){let size=0,s='';for await(const c of req){size+=c.length;if(size>2048)throw Error('Request body exceeds local control limit.');s+=c;}return JSON.parse(s||'{}');}
const authorized=req=>Date.now()<expiry&&session&&String(req.headers.cookie??'').split(';').some(c=>equal(c.trim(),`pf_session=${session}`));
const hostAuthorized=req=>!!process.env.PF_HOST_BROWSER_CAP&&String(req.headers.cookie??'').split(';').some(c=>equal(c.trim(),`pf_host=${process.env.PF_HOST_BROWSER_CAP}`));
const hostControl=serveHostControl(native,process.env.PF_HOST_PIPE,process.env.PF_HOST_CONTROL_KEY);
const server=http.createServer(async(req,res)=>{
 try{
  if(req.headers.host!==`127.0.0.1:${port}`)return send(res,403,{error:'Unexpected local bridge host.'});
  const url=new URL(req.url,origin);if(req.method==='POST'&&req.headers.origin!==origin)return send(res,403,{error:'Cross-origin control request refused.'});
  if(url.pathname==='/api/health')return send(res,200,{configured:!!native,error:native?undefined:configurationError});
  if(url.pathname==='/api/session'&&req.method==='POST'){
   if(!hostAuthorized(req))return send(res,403,{error:'Open the authenticated host-launched operator browser. Native QNX authorization is separate.'});
   // Local anti-CSRF session only. QNX registrar type remains the authority boundary.
   await body(req);
   session=crypto.randomBytes(32).toString('hex');csrf=crypto.randomBytes(32).toString('hex');expiry=Date.now()+30*60*1000;const result=native?await native.snapshot():absent(configurationError);return send(res,200,{...result,csrf},{'set-cookie':`pf_session=${session}; HttpOnly; SameSite=Strict; Path=/; Max-Age=1800`});
  }
  if(url.pathname==='/api/state'){
   if(!native)return send(res,200,absent(configurationError));if(!hostAuthorized(req)||!authorized(req))return send(res,200,absent('Authenticated host session required to query native authority.'));
   if(native.busy)return send(res,200,absent('Native operation outstanding; fresh authority verification pending.'));
   try{return send(res,200,await native.snapshot());}catch(e){return send(res,200,absent(e.message));}
  }
  if(url.pathname==='/api/action'&&req.method==='POST'){
   if(!native)return send(res,503,{error:configurationError});if(!hostAuthorized(req)||!authorized(req)||!equal(req.headers['x-pf-csrf'],csrf))return send(res,403,{error:'Authenticated host session and CSRF required; native registrar authorization is separate.'});
   const input=await body(req);if(!['assign','begin','cutover','refuse','activate','late','fresh','recovery-fresh','recovery-more'].includes(input.action))return send(res,400,{error:'Operation is not allowlisted.'});
   try{return send(res,200,await native.action(input.action));}catch(e){return send(res,409,{error:e.message});}
  }
  if(req.method!=='GET'||url.pathname.startsWith('/api/'))return send(res,404,{error:'No such product operation.'});
  const relative=url.pathname==='/'?'index.html':url.pathname.slice(1);const file=path.resolve(root,'public',relative);if(!file.startsWith(path.join(root,'public')+path.sep)||!fs.existsSync(file)||!fs.statSync(file).isFile())return send(res,404,{error:'Product resource unavailable.'});
  const mime={'.html':'text/html; charset=utf-8','.css':'text/css; charset=utf-8','.js':'text/javascript; charset=utf-8','.map':'application/json'};res.writeHead(200,{...headers,'content-type':mime[path.extname(file)]??'application/octet-stream'});fs.createReadStream(file).pipe(res);
 }catch(e){send(res,400,{error:e.message});}
});
server.listen(port,'127.0.0.1',()=>console.log(`PF_PRODUCT_READY=${origin}; NATIVE_CONFIGURED=${!!native}; no fixture transport`));
const stop=()=>{native?.stop();hostControl?.close();server.close(()=>process.exit(0));};process.on('SIGINT',stop);process.on('SIGTERM',stop);
