const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const {webcrypto}=require('node:crypto');
const path=require('node:path');
const html=fs.readFileSync(path.join(__dirname,'../../deployment_components/captive_portal/phone-setup.html'),'utf8');
const script=html.match(/<script>([\s\S]*)<\/script>/)[1];
class Element{constructor(){this.value='';this.checked=false;this.hidden=true;this.disabled=false;this.textContent='';this.children=[];this.classList={toggle(){}}}appendChild(e){this.children.push(e)}replaceChildren(){this.children=[]}focus(){}select(){}setSelectionRange(){}click(){this.clicked=true}}
async function page(paired=false,{crypto=webcrypto,errorAfterSave=false}={}){
 const elements=new Map(),calls=[],created=[];
 const config={name:'fpa-appliance',mac:'02:00:00:00:00:01',paired,token:'test-session',job:'idle',aps:[{}, {ssid:'<img src=x onerror=bad()>',lock:true}]};
 const context={crypto,isSecureContext:false,navigator:{},Blob,Uint8Array,URLSearchParams,URL:{createObjectURL(){return 'blob:test'},revokeObjectURL(){}},btoa:s=>Buffer.from(s,'binary').toString('base64'),document:{getElementById(id){if(!elements.has(id))elements.set(id,new Element);return elements.get(id)},createElement(){const e=new Element;created.push(e);return e},execCommand(cmd){return cmd==='copy'}},setTimeout:f=>queueMicrotask(f),location:{reload(){}},fetch:async(url,options={})=>{calls.push({url,options});if(options.method==='POST')return{ok:true,text:async()=>''};return{ok:true,json:async()=>({...config,job:calls.some(c=>c.options.method==='POST')?(errorAfterSave?'error':'restarting'):'idle',paired:errorAfterSave||config.paired})}}};
 vm.createContext(context);vm.runInContext(script,context);await new Promise(setImmediate);
 return{elements,calls,created,context,config,e:id=>context.document.getElementById(id)};
}
(async()=>{
 let p=await page();assert.equal(p.e('key').value.length,44);assert.equal(Buffer.from(p.e('key').value,'base64').length,32);assert.equal(p.e('pairing').hidden,false);assert.equal(p.e('networks').children[1].textContent,'<img src=x onerror=bad()>');assert.equal(p.e('networks').children[1].innerHTML,undefined);
 p.e('ssid').value='Home';p.e('psk').value='phone-test-password';p.e('setup').onsubmit({preventDefault(){}});assert(!p.calls.some(c=>c.options.method==='POST'));assert.match(p.e('status').textContent,/Save/);
 await p.e('copy').onclick();assert.match(p.e('status').textContent,/copied/);p.e('download').onclick();assert.match(p.created.at(-1).download,/recovery.txt/);
 p.e('saved').checked=true;p.e('setup').onsubmit({preventDefault(){}});await new Promise(setImmediate);let post=p.calls.find(c=>c.options.method==='POST');let fields=new URLSearchParams(post.options.body);assert.equal(fields.get('key').length,64);assert.equal(Buffer.from(fields.get('key'),'hex').toString('base64'),p.e('key').value);assert.equal(fields.get('token'),'test-session');assert.equal(p.e('next').hidden,false);assert.equal(p.e('factory').hidden,true);
 const first=p.e('key').value;await p.e('refresh').onclick();assert.equal(p.e('key').value,first);assert.equal(p.e('networks').children.length,2);p=await page();assert.notEqual(first,p.e('key').value);
 p=await page(true);assert.equal(p.e('pairing').hidden,true);assert.equal(p.e('key').value,'');assert.equal(p.e('keep-key').hidden,false);p.e('ssid').value='Other';p.e('psk').value='other-password';p.e('setup').onsubmit({preventDefault(){}});await new Promise(setImmediate);fields=new URLSearchParams(p.calls.find(c=>c.options.method==='POST').options.body);assert.equal(fields.has('key'),false);
 p=await page(true);p.e('reset').onclick();assert(!p.calls.some(c=>c.options.method==='POST'));p.e('confirm').value='RESET';p.e('reset').onclick();await new Promise(setImmediate);assert.equal(p.calls.find(c=>c.options.method==='POST').url,'/factory-reset');assert.equal(p.e('reload').hidden,false);assert.match(p.e('status').textContent,/new key/);
 p=await page(false,{errorAfterSave:true});const retryKey=p.e('key').value;p.e('ssid').value='Home';p.e('psk').value='test-password';p.e('saved').checked=true;p.e('setup').onsubmit({preventDefault(){}});await new Promise(setImmediate);assert.match(p.e('status').textContent,/retry/);p.e('setup').onsubmit({preventDefault(){}});await new Promise(setImmediate);const retries=p.calls.filter(c=>c.options.method==='POST');assert.equal(retries.length,2);assert.equal(new URLSearchParams(retries[1].options.body).has('key'),false);assert.equal(p.e('key').value,retryKey);
 p=await page(false,{crypto:null});assert.equal(p.e('setup').hidden,true);assert.match(p.e('status').textContent,/secure key/);
 assert(!/localStorage|sessionStorage|console\.log/.test(script));
 console.log('PASS: phone key generation, copy/recovery download, save acknowledgement, safe network labels, POST-only secrets, paired Wi-Fi preservation, factory confirmation, new-key rotation and unavailable RNG');
})().catch(error=>{console.error(error);process.exit(1)});
