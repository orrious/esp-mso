'use strict';
// Captures retain the exact 3072 USB bytes. Recompute readings from the selected
// serial profile, just as for live data. Never turn a replay into a command.
// Accept the original v1 capture identifier on import.
const isCapture = doc => ['esp-sigrok-capture','esp-mso-capture'].includes(doc?.format);
const CaptureFile=(()=>{
 function validateProfiles(data){
  if(!data||typeof data!=='object'||Array.isArray(data))throw Error('Expected profiles.json');
  for(const [sn,settings] of Object.entries(data)){
   if(!/^4\d{18}$/.test(sn)||!settings||typeof settings!=='object'||Array.isArray(settings))
    throw Error('Invalid MSO serial or profile');
   for(const [key,v] of Object.entries(settings)){
    if(key==='clock_ppm'){
     if(!Number.isFinite(v)||Math.abs(v)>10000)throw Error('Clock correction out of range');
    }else if(!['1','10'].includes(key)||!v||typeof v!=='object'||Array.isArray(v)||
      ('enabled' in v&&typeof v.enabled!=='boolean')||
      (v.enabled!==false&&(!Number.isFinite(v.gain)||v.gain<=.5||v.gain>=1.5||
        !Number.isFinite(v.offset)||Math.abs(v.offset)>.25*Number(key)))||
      ('range_v' in v&&(!Array.isArray(v.range_v)||v.range_v.length!==2||!v.range_v.every(Number.isFinite))))
      throw Error('Check '+sn+' / '+key+' calibration');
   }
  }
  return data;
 }
 const fields=['id','serial','label','rate','probe','mv','fall','auto','scale','half','source','pos','width','family','ac','offset','mode','word','mask','shift','output'];
 function save(frame){
  if(!frame?.bytes||frame.bytes.length!==3072)throw Error('No complete trace available');
  const doc={format:'esp-sigrok-capture',version:1,raw:btoa(String.fromCharCode(...frame.bytes))};
  for(const key of fields)doc[key]=frame[key];
  return JSON.stringify(doc);
 }
 function load(doc){
  if(!isCapture(doc)||doc.version!==1||typeof doc.raw!=='string'||doc.raw.length!==4096||
    typeof doc.serial!=='string'||!/^4\d{18}$|^$/.test(doc.serial)||!['TRIGGERED','FORCED','DEMO'].includes(doc.label)||
    ![1,10].includes(doc.probe)||!Number.isInteger(doc.rate)||doc.rate<0||doc.rate>=rates.length||
    doc.half!==rates[doc.rate]*2||!(doc.scale>0&&doc.scale<1)||Math.abs(doc.shift)>100)
    throw Error('Invalid capture header');
  const result={};
  for(const key of fields){
   if(key!=='label'&&key!=='serial'&&!Number.isFinite(doc[key]))throw Error('Invalid capture field '+key);
   result[key]=doc[key];
  }
  const bytes=Uint8Array.from(atob(doc.raw),ch=>ch.charCodeAt(0));
  return {...result,bytes,...decode(bytes,doc.scale,doc.shift)};
 }
 return {save,load,validateProfiles};
})();
if(typeof module!=='undefined')module.exports=CaptureFile;
else setupLibrary();

function profileOptions(sn,probe){
 const p=profiles[sn],entry=p?.[probe];
 $('profile').options[1].disabled=!entry||entry.enabled===false;
 $('clock').options[1].disabled=p?.clock_ppm===undefined;
 $('clock').options[1].text=p?.clock_ppm===undefined?'Corrected':p.clock_ppm+' ppm';
 for(const id of ['profile','clock'])if($(id).options[1].disabled)$(id).selectedIndex=0;
}
function libraryRefresh(){
 $('recordInfo').textContent=f?(replaying?'Replay':hold?'Frozen':'Live')+' · #'+f.id+' · '+(f.serial||'Demo'):'No complete capture';
 $('savePC').disabled=$('toCard').disabled=!f;
 $('snapshot').disabled=!f||replaying;
 $('snapshot').textContent=hold?'Resume live':'Freeze latest';
}
function frameInfo(label,id,panel){
 $('sdArea').hidden=panel!=='LCD7';
 if(!$('library').hidden)libraryRefresh();
}
function setupLibrary(){
 async function request(url,opts={}){
  const res=await fetch(url,{cache:'no-store',signal:AbortSignal.timeout(10000),...opts});
  const text=await res.text();
  if(!res.ok)throw Error(text.replace(/<[^>]*>/g,' ').slice(0,180));
  return text;
 }
 function useProfiles(data){
  profiles=CaptureFile.validateProfiles(data);
  $('profileState').textContent=Object.keys(data).length+' instrument profiles';
  for(const key of Object.keys(trims))delete trims[key];
  selectedZero='';if(f){profileOptions(f.serial,f.probe);draw()}
 }
 request('/profiles.json').then(t=>useProfiles(JSON.parse(t))).catch(()=>{
  $('profileState').textContent='Profiles unavailable · using factory calibration';
 });
 async function importProfiles(data){
  CaptureFile.validateProfiles(data);
  if(!Object.keys(data).length)throw Error('No serial profiles found');
  const merged={...profiles,...data},body=JSON.stringify(merged);
  if(new TextEncoder().encode(body).length>3072)throw Error('Profile store limit is 3072 bytes');
  if(!confirm('Store corrections on ESP-Sigrok for '+Object.keys(data).join(', ')+'? Matching serial entries will be replaced.'))return;
  const saved=await request('/profiles.json',{method:'POST',headers:{'X-MSO-Control':'1'},body});
  useProfiles(JSON.parse(saved));
 }
 function replay(data,name){
  const record=CaptureFile.load(data);
  replaying=true;freeze(true);f=record;zoom=null;drag=null;manual.a=manual.b=undefined;
  $('status').textContent='REPLAY';$('replayName').textContent=name;$('replayBar').hidden=false;
  for(const id of ['run','single','apply','freeze','bnc','d0','check'])$(id).disabled=true;
  $('csv').disabled=false;profileOptions(f.serial,f.probe);$('scopeTab').click();draw();
 }
 bind('backLive',()=>{
  replaying=false;freeze(false);initialized=false;zoom=null;f=null;plot=null;
  $('replayBar').hidden=true;$('status').textContent='Connecting…';$('csv').disabled=true;
  for(const id of ['run','single','apply','freeze','bnc','d0','check'])$(id).disabled=false;
  ctx.clearRect(0,0,canvas.width,canvas.height);
  for(const id of ['stats','cursors','detail','cal','diff'])$(id).textContent='';
 });
 async function open(text,name,kind){
  const data=JSON.parse(text);
  if(kind==='MSO'||(!kind&&isCapture(data)))replay(data,name);
  else if(kind==='PAT'||(!kind&&data?.format==='mso19-pattern'))generatorStatus.load(PatternFile.parse(text),name);
  else await importProfiles(data);
 }
 bind('snapshot',()=>{freeze(!hold);libraryRefresh()});
 bind('savePC',()=>download('capture-'+f.id+'.mso',CaptureFile.save(f)));
 let fileKind;
 for(const id of ['openPC','loadProfiles'])bind(id,()=>{
  fileKind=id==='loadProfiles'?'CAL':null;$('uploadPC').click();
 });
 $('uploadPC').onchange=async e=>{
  const file=e.target.files[0];if(!file)return;
  try{
   if(file.size>65536)throw Error('File too large');
   await open(await file.text(),file.name,fileKind);
  }catch(err){$('msg').textContent=err.message}finally{e.target.value=''}
 };
 bind('saveProfiles',()=>download('profiles.json',JSON.stringify(profiles,null,2)));
 function card(op,name='',body){
  return request('/card',{method:'POST',headers:{'X-Card':op,'X-File':name},body});
 }
 function rowButton(row,label,fn){
  const b=document.createElement('button');b.textContent=label;
  b.onclick=async()=>{try{$('msg').textContent='';await fn()}catch(e){$('msg').textContent=e.message}};
  row.append(b);
 }
 async function list(op='list'){
  const result=await card(op);
  $('listing').replaceChildren();
  if(result==='unmounted'){$('space').textContent='Unmounted';return}
  const [space,...files]=result.trim().split('\n');
  const [free,total]=space.split(' ').map(Number);
  $('space').textContent=fmt(free/1048576,5)+' / '+fmt(total/1048576,5)+' MiB free · '+files.length+' files';
  for(const name of files.sort()){
   const row=document.createElement('div'),title=document.createElement('strong');
   const kind=name.split('.')[1];title.textContent=name;row.className='row';row.append(title);
   rowButton(row,{MSO:'Replay',PAT:'Edit pattern',CAL:'Import corrections'}[kind],async()=>open(await card('read',name),name,kind));
   rowButton(row,'Download',async()=>download(kind==='PAT'?name.split('.')[0]+'.mso-pattern.json':kind==='CAL'?'profiles.json':name,await card('read',name)));
   rowButton(row,'Delete',async()=>{
    if(confirm('Delete '+name+' from the SD card?')){await card('delete',name);await list()}
   });
   $('listing').append(row);
  }
 }
 bind('mount',()=>list('mount'));bind('eject',()=>list('eject'));bind('refreshCard',()=>list());
 async function save(kind,data){
  const base=$('baseName').value.trim().toUpperCase();
  if(!/^[A-Z0-9_-]{1,8}$/.test(base))throw Error('Use a name of 1–8 letters, digits, hyphens or underscores');
  if(await card('save',base+'.'+kind,data)!=='OK')throw Error('Mount the card first');
  await list();
 }
 bind('toCard',()=>save('MSO',CaptureFile.save(f)));
 bind('patternCard',()=>save('PAT',JSON.stringify(generatorStatus.config())));
 bind('calCard',()=>save('CAL',JSON.stringify(profiles)));
}
