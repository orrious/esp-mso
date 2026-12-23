// Build a standalone test page with an in-memory instrument and SD card.
const fs=require('node:fs');
let html=fs.readFileSync('main/index.html','utf8');
const js=name=>fs.readFileSync('main/'+name,'utf8');
const fake=`<script>
var wifiRequests=[],cardFiles={},requests=[],profilesFile=${JSON.stringify(js('profiles.json'))};
window.confirm=()=>true;
window.onerror=(msg,src,line)=>document.title='FAILED '+msg+' '+line;
window.fetch=async (url,opt={})=>{
 if(url==='/frame')return new Response(new Uint8Array(3072),{headers:{
 'X-MSO':'TRIGGERED,1858,9,10,1500,0,1,0.043024998,1000','X-Inputs':'0,500,50,5,0,0,0,1,4294967294,0,0,4302534450012345678,1,0,4,0',
 'X-Panel':'LCD7','X-WiFi-Setup':'1','X-WiFi':'Access point only','X-Generator':'1,0,0,0','X-Battery':'3.950 V  70%','X-Progress':'Reading samples'}});
 if(url==='/profiles.json'){if(opt.body)profilesFile=opt.body;return new Response(profilesFile)}
 if(url==='/wifi'){wifiRequests.push(opt);return new Response('OK')}
 if(url==='/settings'){requests.push(opt);return new Response('OK')}
 if(url==='/card'){
  const op=opt.headers['X-Card'],name=opt.headers['X-File'];
  if(op==='read')return new Response(cardFiles[name]);
  if(op==='save')cardFiles[name]=opt.body;
  if(op==='delete')delete cardFiles[name];
  return new Response(op==='list'||op==='mount'?'1000000 2000000\\n'+Object.keys(cardFiles).join('\\n'):op==='eject'?'unmounted':'OK');
 }
 throw Error('unexpected URL');
};
</script>`;
html=html.replace('<script>',()=>fake+'<script>').replace(/<script src="\/(.*?)"><\/script>/g,(_,name)=>'<script>'+js(name)+'</script>');
const tests=async()=>{
 const check=(ok,msg)=>{if(!ok)throw Error(msg+' '+$('msg').textContent)};
 const tick=()=>new Promise(r=>setTimeout(r,50));
 const tap=async id=>{$(id).click();await tick()};
 await tick();await tap('wifiTab');
 check(!$('netSetup').hidden&&!$('wifi').hidden,'Wi-Fi setup');
 $('netName').value='Café';$('netPass').value='short';await tap('joinWifi');
 check(!wifiRequests.length,'short password');
 $('netPass').value='demo only';await tap('joinWifi');
 check(wifiRequests[0].body[0]===5&&new TextDecoder().decode(wifiRequests[0].body.slice(1))==='Cafédemo only'&&!$('netPass').value,'network request');
 await tap('forgetWifi');check(wifiRequests[1].body.length===1&&wifiRequests[1].body[0]===0,'forget');
 await tap('pgTab');check($('wifi').hidden,'hide Wi-Fi');
 check(!$('pgStart').disabled,'online');check($('timing').width>0,'preview');
 $('target').selectedIndex=3;$('freq').value=2000;await tap('laneSquare');
 check(generatorStatus.config().mask===9&&generatorStatus.config().words[0]===9,'combine channels');
 $('kind').selectedIndex=1;$('kind').onchange();$('countN').value=32;await tap('buildPattern');
 check(generatorStatus.config().mask===255,'counter');
 await tap('pgNone');check($('pgStart').disabled,'no outputs');
 $('pgLanes').querySelector('input').click();$('playMode').value='continuous';$('playMode').oninput();
 await tap('pgStart');check(requests[0].body[24]===1&&requests[0].headers['X-MSO-Playback']==='manual','continuous command');
 await tap('pgStop');check(requests[1].body.length===1,'stop');
 await tap('libTab');await tap('mount');$('baseName').value='TEST';
 for(const id of ['toCard','patternCard','calCard'])await tap(id);
 check(Object.keys(cardFiles).length===3,'save');
 const clickRow=async name=>{[...$('listing').querySelectorAll('button')].find(b=>b.textContent===name).click();await tick()};
 await clickRow('Replay');check(replaying&&hold&&f.raw.length===1024,'replay');check(requests.length===2,'no drive in replay');
 await tap('backLive');await tick();await tap('libTab');await clickRow('Import corrections');await clickRow('Edit pattern');
 check(!$('pg').hidden&&generatorStatus.config().words.length===32,'load pattern');
 check(requests.length===2,'no drive from file');
 await tap('libTab');await clickRow('Delete');check(Object.keys(cardFiles).length===2,'delete');
 await tap('eject');check($('space').textContent==='Unmounted','eject');
 await tap('pgTab');check(document.body.scrollWidth<=innerWidth,'responsive');
 $('pgAll').click();document.title='PASSED';
};
fs.writeFileSync(process.argv[2],html.replace('</html>','<script>('+tests.toString()+')().catch(e=>document.title="FAILED "+e.message)</script></html>'));
