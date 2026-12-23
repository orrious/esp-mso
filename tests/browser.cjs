const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const html=fs.readFileSync('main/index.html','utf8'),script=html.split('<script>')[1].split('</script>')[0];
const canvas=new Proxy({},{get:()=>()=>{}});
const nodes={};
for(const m of html.matchAll(/<(\w+)[^>]*?id="(\w+)"([^>]*)>/g)){
 const [_,tag,id,attrs]=m;
 nodes[id]={value:attrs.match(/value="([^"]*)"/)?.[1]||'',selectedIndex:0,checked:true,
 options:Array.from({length:tag==='select'?6:0},()=>({})),add(){},replaceChildren(...items){this.items=items}};
}
const $=id=>{assert(nodes[id],id);return nodes[id]};
let posted,battery='3.950 V  82%',connected=true,offline=false;
const env={document:{getElementById:$,querySelector:()=>({getContext:()=>canvas}),createElement:()=>({})},
Option:class {}, setTimeout(){},AbortSignal,console:{warn(e){if(!offline)throw e}},
fetch:async(url,opts)=>{
 if(url==='/settings'){posted=opts.body;return {ok:true}}
 if(offline)throw Error('offline');
 const raw=new Uint8Array(3072);
 for(let i=0;i<1024;i++)raw.set([0x40,0x78,0x7f],3*i);
 raw[0]=1;
 return {headers:{get:key=>({'X-Battery':battery,'X-MSO':'TRIGGERED,2,10,10,0,0,1,0.043,2000','X-Inputs':'0,500,50,5,0,0,0,1,4294967294,0,0,4302534450012345678,1,0,1,0'})[key]},arrayBuffer:async()=>connected?raw.buffer:new ArrayBuffer(0)};
}};
vm.createContext(env);
const run=code=>vm.runInContext(code,env);
run(script);
run('profiles={"4302534450012345678":{"clock_ppm":-23.1,"10":{"gain":0.99,"offset":0.0875}}}');
setImmediate(async()=>{
 assert.equal(run('rates.length'),20);
 assert.equal(run('f.v[0]'),-.043);
 assert.equal(run('f.d[0]'),255);
 assert.equal(run('f.dt'),.00001);
 assert.equal(run('f.v.length'),1024);
 env.confirm=()=>true;
 run('zeroRow=6');$('level').value='1.25';$('mode').selectedIndex=1;
 await $('bnc').onclick();assert.deepEqual([...posted],[3]);
 assert.equal(run('zeroRow'),6);assert.equal($('level').value,'1.25');assert.equal($('mode').selectedIndex,1);
 await $('stop').onclick();assert.deepEqual([...posted],[1]);
 await $('stopOut').onclick();assert.deepEqual([...posted],[2]);
 posted=undefined;run('zeroRow=4;draw()');$('mode').selectedIndex=0;
 assert.equal(run('plot.y(0)'),202);
 run('canvas.getBoundingClientRect=()=>({left:0,top:0,width:1160,height:canvas.height});canvas.setPointerCapture=()=>{}');
 run('canvas.onpointerdown({clientX:44,clientY:202});canvas.onpointermove({clientX:270,clientY:290});canvas.onpointerup()');
 assert.equal(run('plot.y(0)'),290);
 assert.equal(posted,undefined);
 await env.poll();assert.equal(run('plot.y(0)'),290);
 await $('centerZero').onclick();assert.equal(run('plot.y(0)'),202);
 $('gain').value='0';$('gain').oninput();
 assert.match($('detail').textContent,/1 ms\/div/);
 $('clock').selectedIndex=1;run('draw()');assert.equal(run('f.dt'),.00001/.9999769);
 $('profile').selectedIndex=1;run('draw()');assert(Math.abs(run('f.v[1]')+.08664)<.001);
 $('profile').selectedIndex=0;$('level').value='-1.25';
 await $('single').onclick();
 assert.deepEqual([...posted.slice(0,6)],[10,10,30,251,0,1]);assert.equal(posted[24],2);assert.equal(posted[23],0);
 assert.deepEqual([...env.pattern('1001XXXX 00111010 XXXXXXXX',true)],[0x903a,0xffff0f00]);
 assert.throws(()=>env.pattern('XXXXXXXX',true));
 const wave=Array.from({length:1024},(_,i)=>i%100>=50?3.3:0);
 const m=env.measure(wave,1e-5,.01);assert.equal(m.hz,1000);assert.equal(m.duty,50);
 assert.equal(env.measure(wave.slice(0,90),1e-5,.01).hz,undefined);
 const rc=Array.from({length:1024},(_,i)=>i<200?0:1-Math.exp(-(i-200)/20));
 assert(Math.abs(env.measure(rc,.0005,.01).tr-.02197)<.00005);
 assert.equal(m.tr,undefined);
 assert.equal($('battery').textContent,'Battery 3.950 V  82%');
 battery='off';await env.poll();assert.equal($('battery').hidden,true);
 connected=false;battery='--.--- V  --%';await env.poll();assert.equal($('battery').textContent,'Battery --.--- V  --%');
 assert.equal($('battery').hidden,false);
 await $('freeze').onclick();battery='4.120 V  99%';await env.poll();assert.equal($('battery').textContent,'Battery 4.120 V  99%');
 assert.equal($('status').textContent,'FROZEN');
 offline=true;await env.poll();assert.equal($('battery').textContent,'Battery —');
 console.log('Browser tests passed');
});
