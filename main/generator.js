// Shared Phosphor v1 pattern files contain data only. Playback requires a separate action.
'use strict';
const PatternFile=(()=>{
 const clocks=[100000,1000000,10000000];
 function integer(v,min,max,name){
  if(!Number.isInteger(v)||v<min||v>max)throw Error(name+' must be an integer from '+min+' to '+max);
  return v;
 }
 function validate(p){
  if(!p||Object.keys(p).sort().join()!=='clock_hz,format,loops,mask,mode,version,words'||
     p.format!=='mso19-pattern'||p.version!==1||!clocks.includes(p.clock_hz)||
     !['burst','continuous'].includes(p.mode)||!Array.isArray(p.words))throw Error('Expected a Phosphor v1 pattern');
  integer(p.mask,1,255,'Output mask');
  integer(p.loops,1,127,'Repeats');
  integer(p.words.length,2,1000,'Word count');
  p.words.forEach(w=>integer(w,0,255,'Word'));
  return {...p,loops:p.mode==='burst'?p.loops:1};
 }
 function parse(text){
  // The schema is flat and contains no decimal numbers.
  if((text.match(/:/g)||[]).length!==7||/\d[.eE]/.test(text))throw Error('Invalid or duplicate pattern fields');
  return validate(JSON.parse(text));
 }
 function bytes(text,base){
  const parts=text.trim().split(/[\s,]+/);
  return parts.map(s=>{
   if(!(base===2?/^[01]{8}$/:/^[0-9a-f]{2}$/i).test(s))
    throw Error('Separate complete '+(base===2?'8-bit binary':'two-digit hex')+' bytes with spaces');
   return parseInt(s,base);
  });
 }
 // Python round uses nearest-even at a half tick.
 function round(n){return n%1===.5?2*Math.round((n-.5)/2):Math.round(n)}
 function square(clock,hz,duty,pin){
  integer(hz,1,clock/2,'Frequency');integer(duty,1,99,'Duty');
  const n=integer(round(clock/hz),2,1000,'Ticks per cycle (adjust word clock)');
  const high=Math.max(1,Math.min(n-1,round(n*duty/100)));
  return Array.from({length:n},(_,i)=>i<high?1<<pin:0);
 }
 function serialWords(spi,mode,data){
  const w=[],run=(value,n)=>{for(let i=0;i<n;i++)w.push(value)};
  const idle=mode>>1;let bit=0;
  integer(data.length,1,spi?10:8,'Payload bytes');
  if(spi){run(1+idle*2,14);run(idle*2,5)}
  else{run(48,15);run(16,6);run(0,4)}
  for(const byte of data){
   for(let i=7;i>=0;i--){
    bit=(byte>>i)&1;
    if(spi){
     const first=idle^(mode&1);
     run(bit*4+first*2,6);run(bit*4+(1-first)*2,6);
    }else{run(bit*32,4);run(bit*32+16,6);run(bit*32,3)}
   }
   if(!spi){run(0,4);run(16,6);run(0,3)}
  }
  if(spi){run(idle*2+bit*4,5);run(1+idle*2,14)}
  else{run(0,4);run(16,6);run(48,15)}
  return w;
 }
 function packet(input){
  const p=validate(input),buf=new Uint8Array(1054),view=new DataView(buf.buffer);
  const clock=[10,7,4][clocks.indexOf(p.clock_hz)];
  // Acquire one generator word every two scope samples at the preset rate.
  buf.set([clock-1,10,220,5,0,1,0,244,1,50,5]);
  view.setUint32(15,1,true);view.setUint32(19,0xfffffffe,true);
  buf[23]=3;buf[24]=p.mode==='burst'?2:1;
  view.setUint16(25,p.words.length,true);buf.set([p.loops,p.mask,clock],27);
  for(let i=0;i<1024;i++)buf[i+30]=p.words[i%p.words.length]&p.mask;
  return buf;
 }
 return {parse,validate,bytes,integer,square,serialWords,packet};
})();
if(typeof module!=='undefined')module.exports=PatternFile;
else setupGenerator();

function generatorStatus(...args){generatorStatus.update?.(...args)}
function setupGenerator(){
 const P=PatternFile,lanes=[],c=$('timing'),g=c.getContext('2d');
 const hex=n=>n.toString(16).toUpperCase().padStart(2,'0');
 const pins=m=>lanes.flatMap((_,i)=>m&(1<<i)?['D'+i]:[]).join(', ');
 let words=P.square(100000,1000,50,0),mask=1,dirty=false,painting=null;
 let online=false,active=0,busy=false,fixture=0;
 function tab(pg){
  enable();
  $('wifi').hidden=true;$('wifiTab').setAttribute('aria-pressed','false');
  $('library').hidden=true;$('libTab').setAttribute('aria-pressed','false');
  $('scopeView').hidden=pg;$('pg').hidden=!pg;
  for(const id of ['run','single','stop','freeze','csv'])$(id).hidden=pg;
  $('pgTab').setAttribute('aria-pressed',String(pg));$('scopeTab').setAttribute('aria-pressed',String(!pg));
  $('msg').textContent='';
  if(pg)render();else draw();
 }
 $('wifiTab').onclick=()=>{
  tab(false);$('scopeTab').setAttribute('aria-pressed','false');$('wifiTab').setAttribute('aria-pressed','true');
  $('scopeView').hidden=true;$('wifi').hidden=false;
  for(const id of ['run','single','freeze','csv'])$(id).hidden=true;
 };
 async function changeNetwork(forget){
  const result=$('netResult'),name=new TextEncoder().encode($('netName').value),pass=$('netPass').value;
  if(forget&&!confirm('Forget the saved network and disconnect from the LAN?'))return;
  if(!forget&&(!name.length||name.length>32||!/^[ -~]{8,63}$/.test(pass))){
   result.textContent='Enter a 1–32 byte SSID and an 8–63 character printable ASCII password.';return;
  }
  const body=forget?Uint8Array.of(0):Uint8Array.of(name.length,...name,...new TextEncoder().encode(pass));
  $('joinWifi').disabled=$('forgetWifi').disabled=true;
  $('netPass').value='';result.textContent='Saving…';
  try{
   const res=await fetch('/wifi',{method:'POST',headers:{'X-MSO-Control':'1'},body,signal:AbortSignal.timeout(8000)});
   result.textContent=res.ok?(forget?'Network forgotten.':'Switching to client mode. Check the touchscreen for the new address.'):await res.text();
   if(res.ok)$('netName').value='';
  }catch{result.textContent='Connection changed. Check Settings on the touchscreen.'}
  finally{$('joinWifi').disabled=$('forgetWifi').disabled=false}
 }
 $('joinWifi').onclick=()=>changeNetwork(false);
 $('forgetWifi').onclick=()=>changeNetwork(true);
 $('libTab').onclick=()=>{
  tab(false);$('scopeTab').setAttribute('aria-pressed','false');$('libTab').setAttribute('aria-pressed','true');
  $('scopeView').hidden=true;$('library').hidden=false;
  for(const id of ['run','single','freeze','csv'])$(id).hidden=true;
  if(typeof libraryRefresh==='function')libraryRefresh();
 };
 $('pgTab').onclick=()=>tab(true);$('scopeTab').onclick=()=>tab(false);
 function enable(){
  $('pgStart').disabled=busy||replaying||!online||!!active||!!fixture||!mask||dirty;
  $('pgSave').disabled=!mask||dirty;
 }
 generatorStatus.update=(header,out,pwm,label)=>{
  let [connected,bits,continuous,left]=(header||'').split(',').map(Number);
  online=!!connected;active=out||0;fixture=pwm||0;
  const state=$('pgState');
  state.dataset.live=String(!!active);
  state.textContent=!header?'Offline · output state unknown':!online?'Connect the MSO-19 to enable Start':
    bits?(label==='ARMING'?'Arming':continuous?'Continuous':'Burst')+' · '+pins(bits)+' · cutoff in '+left+' s':
    active||fixture?'Other output active · stop before starting':replaying?'Replay · return to live before starting':'Outputs idle';
  enable();
 };
 function noDraft(){if(dirty)throw Error('Apply or discard the pending byte edits first.')}
 function config(){
  noDraft();
  return P.validate({format:'mso19-pattern',version:1,clock_hz:num('clockHz'),mask,words,
    mode:$('playMode').value,loops:idx('playMode')?1:num('loops')});
 }
 function textWords(){
  const radix=num('radix');
  $('pgBytes').value=words.map(n=>radix===16?hex(n):n.toString(2).padStart(8,'0')).join(' ');
 }
 function loadWords(data,bits){
  $('msg').textContent='';
  P.integer(data.length,2,1000,'Word count');
  words=data;mask=bits;dirty=false;$('pgLength').value=words.length;
  $('pgPan').value=0;textWords();render();
 }
 for(let i=0;i<8;i++){
  const label=document.createElement('label'),box=document.createElement('input');
  box.type='checkbox';box.onchange=()=>{mask^=1<<i;render()};
  label.append(box,'D'+i);$('pgLanes').append(label);lanes.push(box);
  $('target').add(new Option('D'+i));
 }
 function view(){
  const n=Math.min(num('pgZoom')||words.length,words.length);
  $('pgPan').max=words.length-n;$('pgPan').hidden=n===words.length;
  return {n,start:num('pgPan'),width:c.clientWidth};
 }
 function paint(){
  if($('pg').hidden)return;
  const {n,start,width}=view(),dx=width/n,ratio=window.devicePixelRatio||1;
  c.width=Math.round(width*ratio);c.height=Math.round(320*ratio);
  g.scale(ratio,ratio);g.font='12px monospace';g.textBaseline='middle';
  const stride=Math.max(1,Math.ceil(62/dx));
  for(let i=0;i<n;i++){
   const x=i*dx;
   if(i%stride===0){
    g.fillStyle='#92acbd';g.fillText(String(i+start),x+4,16);
   }
   if(dx>=6||i%stride===0){
    g.fillStyle=i%stride===0?'#29404d':'#10232e';g.fillRect(x,30,1,290);
   }
  }
  for(let k=0;k<8;k++){
   const base=32+36*k,bit=1<<k;
   g.fillStyle='#172932';g.fillRect(0,base,width,1);
   g.strokeStyle=mask&bit?'#63e6c6':'#526875';g.lineWidth=1.8;g.beginPath();
   for(let i=0;i<n;i++){
    const y=base+(words[start+i]&bit?8:28);
    if(i)g.lineTo(i*dx,y);else g.moveTo(0,y);
    g.lineTo((i+1)*dx,y);
   }
   g.stroke();
  }
 }
 function render(){
  const clock=num('clockHz'),period=words.length/clock;
  lanes.forEach((box,i)=>box.checked=!!(mask&(1<<i)));
  $('pgSummary').textContent=words.length+' words · '+time(1/clock)+'/word · '+unit(1/period,'Hz')+' repeat';
  $('pgMask').textContent='Drive mask  0x'+hex(mask);
  $('pgLoopBox').hidden=!!idx('playMode');
  $('pgDuration').textContent=idx('playMode')?'Hardware loop · 180 s limit':time(period*num('loops'))+' burst';
  enable();paint();
 }
 function position(e){
  const r=c.getBoundingClientRect(),{n,start}=view();
  return {i:start+clamp(Math.floor((e.clientX-r.left)*n/r.width),0,n-1),k:Math.floor((e.clientY-r.top-32)/36)};
 }
 c.onpointermove=e=>{
  const {i,k}=position(e);
  if(painting&&e.isPrimary){
   const {bit,on,prev}=painting;
   for(let j=Math.min(prev,i);j<=Math.max(prev,i);j++)words[j]=on?words[j]|bit:words[j]&~bit;
   painting.prev=i;paint();
  }
  if(k>=0&&k<8)$('pgPosition').textContent='Word '+i+' · '+time(i/num('clockHz'))+' · 0x'+hex(words[i])+' · D'+k+' = '+((words[i]>>k)&1);
 };
 c.onpointerdown=e=>{
  if(dirty||painting||e.button!==0||!e.isPrimary)return;
  const {i,k}=position(e);if(k<0||k>=8)return;
  c.setPointerCapture(e.pointerId);painting={bit:1<<k,on:!(words[i]&(1<<k)),prev:i};
  c.onpointermove(e);
 };
 c.onlostpointercapture=c.onpointerup=c.onpointercancel=()=>{painting=null;textWords()};
 new ResizeObserver(paint).observe(c);
 $('pgPan').oninput=paint;
 for(const id of ['pgZoom','clockHz','playMode','loops'])$(id).oninput=render;
 $('clockHz').onchange=showKind;
 $('pgAll').onclick=()=>{mask=255;render()};$('pgNone').onclick=()=>{mask=0;render()};
 bind('pgResize',()=>{noDraft();const n=P.integer(num('pgLength'),2,1000,'Word count');
  loadWords(Array.from({length:n},(_,i)=>words[i]??0),mask)});
 $('pgBytes').oninput=()=>{dirty=true;enable()};
 $('radix').onchange=()=>{if(!dirty)textWords()};
 bind('pgApply',()=>loadWords(P.bytes($('pgBytes').value,num('radix')),mask));
 bind('pgRevert',()=>{dirty=false;textWords();enable()});
 function showKind(){
  const k=idx('kind');
  for(const id of ['freqBox','dutyBox','targetBox'])$(id).hidden=k!==0;
  $('laneSquare').hidden=k!==0;
  $('countBox').hidden=$('countLen').hidden=k!==1;
  $('busBox').hidden=k<4;$('spiBox').hidden=k!==4;
  $('buildPattern').textContent=k===2||k===3?'Edit bytes':'Generate';
  $('pgHint').textContent=['Generate replaces the pattern. Set lane changes only the selected channel.',
   'Increment one byte each tick, wrapping at 255. Enables all eight lanes.',
   'Enter hex bytes such as 00 FF 55 AA. The lane checkboxes select the driven pins.',
   'Enter binary bytes such as 00000001 00000010. The leftmost bit is D7.',
   'D0 /CS · D1 SCK · D2 MOSI · MSB first · 12 ticks per bit',
   'Synthetic D4 SCL · D5 SDA · 13 ticks per bit · ACK driven low. Isolated loopback only, never connect a live bus.'][k];
 }
 $('kind').onchange=showKind;
 bind('laneSquare',()=>{
  noDraft();
  const pin=idx('target'),bit=1<<pin,clock=num('clockHz');
  const wave=P.square(clock,num('freq'),num('duty'),pin);
  // Repeat both periods out to their smallest common length to avoid a partial pulse.
  let a=words.length,b=wave.length;
  while(b)[a,b]=[b,a%b];
  const count=words.length*wave.length/a;
  if(count>1000)throw Error('Combined period exceeds 1000 words. Choose a compatible frequency.');
  loadWords(Array.from({length:count},(_,i)=>(words[i%words.length]&~bit)|wave[i%wave.length]),mask|bit);
  $('pgHint').textContent='D'+pin+' updated · '+unit(clock/wave.length,'Hz')+' · '+fmt(100*wave.filter(Boolean).length/wave.length)+'% high. Other lanes preserved.';
 });
 bind('buildPattern',()=>{
  noDraft();const k=idx('kind');
  if(k===0){
   const pin=idx('target'),a=P.square(num('clockHz'),num('freq'),num('duty'),pin);
   loadWords(a,1<<pin);
   $('pgHint').textContent='Actual square wave · '+unit(num('clockHz')/a.length,'Hz')+' · '+fmt(100*a.filter(Boolean).length/a.length)+'% high';
  }else if(k===1){
   const start=P.integer(num('firstByte'),0,255,'Start byte');
   loadWords(Array.from({length:P.integer(num('countN'),2,1000,'Steps')},(_,i)=>(start+i)&255),255);
  }else if(k<=3){
   $('radix').selectedIndex=k-2;textWords();$('bytePanel').open=true;$('pgBytes').focus();$('pgBytes').select();
  }else loadWords(P.serialWords(k===4,idx('spiMode'),P.bytes($('payload').value,16)),k===4?7:48);
 });
 bind('pgSave',()=>download('esp-mso.mso-pattern.json',JSON.stringify(config())+'\n'));
 bind('pgLoad',()=>{noDraft();$('pgFile').click()});
 $('pgFile').onchange=async e=>{
  const file=e.target.files[0];if(!file)return;
  try{
   if(file.size>65536)throw Error('Pattern file too large');
   const p=P.parse(await file.text());
   generatorStatus.load(p,file.name);
  }catch(err){$('msg').textContent=err.message}finally{e.target.value=''}
 };
 bind('pgStart',async()=>{
  if(replaying)throw Error('Return to live before starting output');
  if(!online||active||fixture||busy)return;
  const p=config(),body=P.packet(p);
  if(!confirm('Drive '+pins(mask)+' at the 3.3 V family?\n'+words.length+' words at '+unit(p.clock_hz,'Hz')+' · '+(p.mode==='burst'?p.loops+' repeats':'continuous up to 180 s')+
   '\nDisconnect other drivers and loads. Use isolated test wiring only. This replaces the generator buffer. Masked pins may still load a circuit.'))return;
  busy=true;enable();
  try{await post(body);freeze(false);$('pgState').textContent='Start requested'}finally{busy=false;enable()}
 });
 bind('pgStop',stop);
 generatorStatus.config=config;
 generatorStatus.load=(p,name)=>{
  noDraft();$('clockHz').value=p.clock_hz;$('loops').value=p.loops;$('playMode').value=p.mode;
  loadWords(p.words,p.mask);tab(true);
  $('pgHint').textContent='Loaded '+name+' into the editor. Output unchanged.';
 };
 showKind();textWords();render();
}
