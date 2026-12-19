import {decode,example,analyze} from './audio.js';
import {readProject,unpack,download,pitch} from './files.js';

const $=id=>document.getElementById(id);
const on=(id,fn)=>$(id).onclick=fn;
const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
const pressed=(id,value)=>$(id).setAttribute('aria-pressed',String(value));
const status=text=>$('status').textContent=text;
const seconds=s=>s/doc.rate;
function time(t) {
  const centis=Math.round(t*100);
  return Math.floor(centis/6000)+':'+((centis%6000)/100).toFixed(2).padStart(5,'0');
}
const size=()=>doc.samples.length;
const notes=()=>doc.notes;
const current=()=>notes()[index];
let doc,index=-1,history=[],future=[],saved,job,waiting,drag;
let pos=0,zoom=1,offset=0,top=71,rows=20,step=0,peaks;
let context,player,started,animation,loop=false,synth=false,sourceBuffer,heard,editing;
const dirty=()=>doc&&saved!==notes();
const span=()=>size()/zoom;
const x=s=>100*(s-offset)/span();
const black=m=>[1,3,6,8,10].includes(m%12);
function guide() {
  const demo=!$('demo').hidden&&!dirty();
  const action=demo?'open':notes().length?'export':'transcribe';
  for(const id of ['open','transcribe','export']) $(id).classList.toggle('primary',id===action);
  $('step').textContent=demo?'Play the demo or open your own recording':
    action==='export'?'3 / 3    Review the notes, then export MIDI':'2 / 3    Try Transcribe or add notes manually';
}
function report() {
  guide();
  status(notes().length?notes().length+' notes · '+(dirty()?'Unsaved changes':'Ready'):'No notes. Try a clear solo melody or add notes manually.');
}
function error(message,title='Couldn’t open file') {
  $('problemTitle').textContent=title;
  $('message').textContent=message;
  $('retry').hidden=title!=='Couldn’t open file';
  $('problem').showModal();
}
function exportFile(format) {
  try {
    const file=download({...doc,name:doc.saveName||doc.name},format);
    if(['project','all'].includes(format)) saved=notes();
    guide();
    status('Download requested · '+file);
  } catch {error('Try a smaller file or export the individual tracks.','Export failed');}
}
function refreshTools() {
  const n=current();
  $('undo').disabled=!history.length;
  $('redo').disabled=!future.length;
  $('prev').disabled=index<=0;
  $('next').disabled=index>=notes().length-1;
  for(const k of ['start','end','midi','apply','delete','listen','hear']) $(k).disabled=!n;
  $('pitch').textContent=n?pitch(n.m):'—';
  $('pitch').setAttribute('aria-label',n?'Note '+(index+1)+' of '+notes().length+', '+pitch(n.m):'No selection');
  $('position').textContent=n?'Note '+(index+1)+' of '+notes().length+' · ':'No note selected';
  if(n!==editing) {
    $('start').value=n?seconds(n.s).toFixed(6):'';
    $('end').value=n?seconds(n.e).toFixed(6):'';
    $('midi').value=n?n.m:'';
    editing=n;
  }
  $('out').disabled=zoom===1;
  $('in').disabled=zoom>=maxZoom();
  $('scale').textContent=zoom+'×';
  $('higher').disabled=top>=127;
  $('lower').disabled=top<rows;
}
function resizeCanvas(id) {
  const canvas=$(id), w=canvas.clientWidth,h=canvas.clientHeight,dpr=window.devicePixelRatio||1;
  canvas.width=w*dpr;
  canvas.height=h*dpr;
  const ctx=canvas.getContext('2d');
  ctx.scale(dpr,dpr);
  return {ctx,w,h};
}
function waveform() {
  const {ctx,w,h}=resizeCanvas('wave');
  const unit=span()/w;
  ctx.fillStyle='#2b4c52';
  ctx.fillRect(0,h/2,w,1);
  ctx.fillStyle='#6be0c3';
  for(let i=0;i<w;i++) {
    let a=offset+i*unit, b=a+unit;
    const cache=unit>=512, src=cache?peaks:doc.samples;
    if(cache) { a/=128; b/=128; }
    let peak=0;
    for(let j=Math.floor(a);j<Math.min(b,src.length);j++) peak=Math.max(peak,Math.abs(src[j]));
    const radius=Math.min(1,peak*1.14)*h*.46;
    ctx.fillRect(i,h/2-radius,1,2*radius);
  }
}
function ruler() {
  const {ctx,w,h}=resizeCanvas('ruler');
  const unit=seconds(span())*76/w;
  const tick=[.01,.02,.05,.1,.2,.25,.5,1,2,5,10,15,30,60,120,300,600].find(t=>t>=unit)||1200;
  ctx.font='12px Consolas, monospace';
  ctx.fillStyle='#bdcddd';
  const width=tick*doc.rate*w/span();
  for(let i=Math.ceil(seconds(offset)/tick-1e-7);i*tick<=seconds(offset+span());i++) {
    const left=x(i*tick*doc.rate)*w/100;
    ctx.fillRect(left,h-7,1,7);
    const label=time(i*tick);
    ctx.fillText(tick>=1?label.slice(0,-3):label,left+5,18);
  }
  const bg=$('blocks').style;
  bg.backgroundImage='linear-gradient(to right,#56677c77 1px,transparent 1px),linear-gradient(to right,#47596b55 1px,transparent 1px),linear-gradient(to bottom,#101a2455 50%,transparent 50%),linear-gradient(to bottom,#47596b55 1px, transparent 1px)';
  bg.backgroundSize=width+'px 100%,'+width/4+'px 100%,100% '+step*2+'px,100% '+step+'px';
  const start=-offset*w/span();
  bg.backgroundPosition=start+'px 0,'+start+'px 0,0 0,0 0';
}
function keys() {
  $('keys').replaceChildren();
  for(let i=0;i<rows;i++) {
    const m=top-i,key=document.createElement('button');
    key.textContent=pitch(m);
    key.title='Hear '+pitch(m);
    key.style.top=i*step+'px';
    key.style.height=step+'px';
    key.classList.toggle('black',black(m));
    key.classList.toggle('active',current()?.m===m);
    key.onclick=()=>tone(m);
    $('keys').append(key);
  }
}
function blocks() {
  const layer=$('blocks');
  layer.replaceChildren();
  const px=layer.clientWidth/span();
  for(let i=0;i<notes().length;i++) {
    const {s,e,m,review}=notes()[i];
    if(s>offset+span()) break;
    if(e<offset||m>top||m<=top-rows) continue;
    const el=document.createElement('div'), width=(e-s)*px;
    el.className='bar'+(index===i?' selected':'');
    el.dataset.index=i;
    el.title=pitch(m)+' · '+seconds(s).toFixed(3)+' – '+seconds(e).toFixed(3)+' s'+(review?' · Review pitch':'');
    Object.assign(el.style,{top:(top-m)*step+1+'px',height:step-2+'px',left:x(s)+'%',width:Math.max(3,width-1)+'px'});
    if(width>20) el.textContent=pitch(m)+(review?'*':'');
    else el.style.padding='0';
    if(width>=16) el.append(document.createElement('i'));
    layer.append(el);
  }
}
function cursor() {
  $('head').style.left='min(calc(100% - 2px), '+x(pos)+'%)';
  $('head').hidden=pos<offset||pos>offset+span();
  $('timer').textContent=time(seconds(pos));
  $('seek').value=Math.round(pos);
}
function draw() {
  if(!doc) return;
  top=clamp(top,rows-1,127);
  offset=clamp(offset,0,size()-span());
  step=$('grid').clientHeight/rows;
  waveform(); ruler(); keys(); blocks(); cursor(); refreshTools();
}
function fit() {
  offset=0; zoom=1;
  let lo=127,hi=0;
  for(const n of notes()) {lo=Math.min(lo,n.m);hi=Math.max(hi,n.m);}
  const limit=Math.max(12,Math.floor($('grid').clientHeight/16));
  rows=clamp(hi-lo+5,Math.min(19,limit),limit);
  top=notes().length?Math.ceil((hi+lo+rows-1)/2):70;
  if(current()&&(current().m>top||current().m<=top-rows)) top=current().m+Math.floor(rows/2);
  draw();
}
function maxZoom() {return Math.min(4096,2**Math.max(0,Math.ceil(Math.log2(seconds(size())/.5))));}
function magnify(factor) {
  zoom=clamp(zoom*factor,1,maxZoom());
  offset=pos-span()*.35;
  draw();
}
function reveal() {
  if(pos<offset||pos>=offset+span()) { offset=pos-.1*span(); draw(); }
  else cursor();
}

// Playback uses one buffer source and an audio clock, independent of repaint speed.
function audioContext() {
  context??=new AudioContext();
  context.resume();
  return context;
}
const hz=m=>440*2**((m-69)/12);
function tone(m) {
  const ctx=audioContext(), osc=ctx.createOscillator(), gain=ctx.createGain(), t=ctx.currentTime;
  osc.frequency.value=hz(m);
  gain.gain.setValueAtTime(0,t);
  gain.gain.linearRampToValueAtTime(.22,t+.01);
  gain.gain.exponentialRampToValueAtTime(.001,t+.55);
  osc.connect(gain).connect(ctx.destination);
  osc.start(); osc.stop(t+.56);
}
function playback(ctx,notesMode=synth) {
  if(!notesMode&&sourceBuffer) return sourceBuffer;
  const buffer=ctx.createBuffer(1,size(),doc.rate);
  if(!notesMode) {
    buffer.copyToChannel(doc.samples,0);
    sourceBuffer=buffer;
  } else {
    const data=buffer.getChannelData(0);
    for(const n of notes()) {
      const f=hz(n.m)*2*Math.PI/doc.rate;
      for(let j=n.s;j<n.e;j++) data[j]=.22*Math.min(1,(j-n.s)/180,(n.e-j)/550)*Math.sin(f*(j-n.s));
    }
  }
  return buffer;
}
function pause() {
  cancelAnimationFrame(animation);
  if(heard) {heard.stop();heard.disconnect();heard=null;}
  if(player) { player.stop(); player.disconnect(); player=null; }
  $('play').querySelector('use').setAttribute('href','#i-play');
  $('play').querySelector('span').textContent='Play';
  $('play').title='Play';
  $('play').setAttribute('aria-label','Play');
}
function play() {
  if(pos>=size()) pos=0;
  const ctx=audioContext();
  const buffer=playback(ctx);
  player=ctx.createBufferSource();
  player.buffer=buffer;
  player.loop=loop;
  player.connect(ctx.destination);
  started=ctx.currentTime-seconds(pos);
  player.start(0,seconds(pos));
  $('play').querySelector('use').setAttribute('href','#i-pause');
  $('play').querySelector('span').textContent='Pause';
  $('play').title='Pause';
  $('play').setAttribute('aria-label','Pause');
  function tick() {
    pos=Math.max(0,Math.round((ctx.currentTime-started)*doc.rate));
    if(loop) pos%=size();
    if(pos>=size()) { pause(); pos=size(); }
    else animation=requestAnimationFrame(tick);
    reveal();
  }
  tick();
}
function seek(to) {
  const resume=!!player;
  pause(); pos=clamp(Math.round(to),0,size());
  reveal();
  if(resume) play();
}
function mode(value) {
  synth=value;
  pressed('source',!synth); pressed('notes',synth);
  if(player) seek(pos);
}

function select(i,preview=false) {
  if(!notes()[i]) return;
  pause(); index=i; pos=current().s;
  const m=current().m;
  if(m>top||m<=top-rows) top=m+Math.floor(rows/2);
  if(pos<offset||pos>=offset+span()) offset=pos-.15*span();
  draw();
  if(preview) tone(m);
}
const snapshot=()=>({notes:notes(),index});
function apply(next,i) {
  pause();
  history.push(snapshot());
  if(history.length>Math.min(80,Math.max(5,Math.floor(300000/Math.max(1,next.length))))) history.shift();
  future=[]; doc.notes=next; index=i;
  if(current()) select(index); else draw();
  report();
}
function restore(from,to) {
  if(!from.length) return;
  pause(); to.push(snapshot());
  const old=from.pop();
  doc.notes=old.notes; index=old.index;
  if(current()) select(index); else draw();
  report();
}
function revised(n,values) {
  return {...n,...values,edit:1,c:n.m===values.m||values.m==null?n.c:0,review:0};
}
function change(values) {
  const a=notes().slice();
  a[index]=revised(current(),values);
  apply(a,index);
}
function add(sample,m) {
  pause();
  const a=notes().slice();
  let i=a.findIndex(n=>n.e>sample);
  if(i<0) i=a.length;
  const e=Math.min(a[i]?.s??size(),sample+Math.round(doc.rate*.25));
  if(e<=sample||a.length>=100000) {status('Choose an empty gap before adding a note.');return;}
  a.splice(i,0,{s:sample,e,m,c:0,review:0,edit:1});
  apply(a,i); tone(m);
}
function remove() {
  if(!current()) return;
  const start=current().s;
  const a=notes().slice();
  a.splice(index,1);
  apply(a,Math.min(index,a.length-1));
  seek(start);
}
function applyFields(event) {
  event.preventDefault();
  const n=current();
  if(!n) return;
  const s=Math.round($('start').valueAsNumber*doc.rate);
  const e=Math.round($('end').valueAsNumber*doc.rate);
  const m=$('midi').valueAsNumber;
  if(s<(notes()[index-1]?.e??0)||e>(notes()[index+1]?.s??size())||s>=e) {
    status('Keep start before end, inside the recording and clear of adjacent notes.');
    $('start').focus();
    return;
  }
  if(s!==n.s||e!==n.e||m!==n.m) change({s,e,m});
  $('grid').focus({preventScroll:true});
}
function hearSource() {
  pause();
  const ctx=audioContext(), n=current();
  heard=ctx.createBufferSource();
  heard.buffer=playback(ctx,false);
  heard.connect(ctx.destination);
  heard.start(0,seconds(n.s),seconds(n.e-n.s));
}
async function transcribe() {
  if(job||!doc) return;
  if(notes().length&&!confirm('Create a new draft over the current notes? Undo restores them.')) return;
  pause();
  const controller=new AbortController();
  job=controller;
  $('progress').textContent='Transcribing locally…';
  $('busy').showModal();
  try {
    const result=await analyze(doc,null,controller.signal);
    controller.signal.throwIfAborted();
    apply(result.notes,result.notes.length?0:-1);
    fit();
  } catch(e) {
    if(!controller.signal.aborted) error(e.message,'Transcription failed');
  } finally {
    if(job===controller) { job=null; $('busy').close(); }
  }
}
function at(event) {
  const rect=$('grid').getBoundingClientRect();
  return clamp(Math.round(offset+span()*(event.clientX-rect.left)/rect.width),0,size());
}
function row(event) {
  return clamp(top-Math.floor((event.clientY-$('grid').getBoundingClientRect().top)/step),0,127);
}
$('grid').onpointerdown=e=>{
  if(!doc||e.button!==0||drag) return;
  const el=e.target.closest('.bar');
  $('grid').focus({preventScroll:true});
  if(!el) {seek(at(e));return;}
  pause(); index=Number(el.dataset.index);
  drag={id:e.pointerId,anchor:at(e),resize:e.target.tagName==='I',y:e.clientY,before:notes(),note:current()};
  $('grid').setPointerCapture(e.pointerId);
  pos=current().s;
  keys(); blocks(); cursor(); refreshTools();
};
$('grid').onpointermove=e=>{
  if(!drag||drag.id!==e.pointerId) return;
  const {before,note:n,anchor,y,resize}=drag;
  const left=before[index-1]?.e??0,right=before[index+1]?.s??size();
  const d=clamp(at(e)-anchor,left-n.s,right-n.e);
  const values=resize?{e:clamp(n.e+at(e)-anchor,n.s+1,right)}
    :{s:n.s+d,e:n.e+d,m:clamp(n.m-Math.round((e.clientY-y)/step),0,127)};
  doc.notes=before.slice();
  if(values.e!==n.e||(!resize&&values.m!==n.m)) doc.notes[index]=revised(n,values);
  blocks(); refreshTools();
};
function finishDrag(cancel=false) {
  if(!drag) return;
  const {before,note}=drag, after=notes();
  doc.notes=before; drag=null;
  if(!cancel&&after[index]!==note) {apply(after,index);tone(current().m);}
  else draw();
}
$('grid').onpointerup=()=>finishDrag();
$('grid').onlostpointercapture=()=>finishDrag(true);
$('grid').ondblclick=e=>{if(doc&&!e.target.closest('.bar')) add(at(e),row(e));};
for(const id of ['ruler','wave']) {
  $(id).onpointerdown=e=>{if(doc) {$(id).setPointerCapture(e.pointerId);seek(at(e));}};
  $(id).onpointermove=e=>{if($(id).hasPointerCapture(e.pointerId)) seek(at(e));};
}

async function load(files=[]) {
  if(job) job.abort();
  pause();
  const controller=new AbortController(), {signal}=controller;
  job=controller;
  const demo=!files.length;
  const show=text=>{ $('progress').textContent=text; $('busy').showModal(); };
  if(!demo||doc) show(demo?'Preparing demo…':'Opening recording…');
  try {
    const list=[...files];
    if(list.length>2||list.some(f=>f.size>192*1024**2)) throw Error('Choose one recording or a project with its WAV, up to 192 MiB per file.');
    const stk=list.find(f=>/\.stk$/i.test(f.name)), file=list.find(f=>f!==stk);
    let project=waiting, buffer;
    waiting=null;
    if(stk) {
      if(stk.size>16000000) throw Error('The .stk file is too large.');
      project=readProject(await stk.text());
      if(!file) {
        if(list.length!==1) throw Error('Select a single .stk and its matching WAV.');
        waiting=project;
        $('busy').close();
        $('problemTitle').textContent='Locate the WAV';
        $('message').textContent='Select '+project.name+' to reopen the project.';
        $('retry').hidden=false;
        $('problem').showModal();
        return;
      }
    }
    if(!demo) {
      buffer=await file.arrayBuffer();
      if(/\.zip$/i.test(file.name)) ({project,audio:buffer}=unpack(buffer));
      else if(list.length===2&&!stk) throw Error('Open one recording at a time.');
    }
    signal.throwIfAborted();
    const audio=demo?example():await decode(buffer);
    signal.throwIfAborted();
    $('progress').textContent=project?'Checking linked WAV…':'Transcribing locally…';
    const result=await analyze(audio,project,signal);
    signal.throwIfAborted();
    const name=demo?'Cedar melody.wav':project?.name||file.name;
    doc={...audio,...result,name};
    peaks=new Float32Array(Math.ceil(size()/128));
    for(let i=0;i<size();i++) peaks[i>>7]=Math.max(peaks[i>>7],Math.abs(audio.samples[i]));
    sourceBuffer=null; history=[]; future=[]; saved=notes();
    index=notes().length?(demo?3:0):-1;
    pos=0;
    $('filename').textContent=name;
    $('demo').hidden=!demo;
    $('meta').textContent=(audio.rate/1000)+' kHz  ·  '+(audio.channels===1?'Mono':'Stereo')+'  ·  '+seconds(size()).toFixed(2)+' s  ·  '+(demo?'Plucked guitar':project?'Saved project':'Local recording');
    $('duration').textContent=' / '+time(seconds(size()));
    $('seek').max=size();
    document.querySelectorAll('.needs,.studio button').forEach(el=>el.disabled=false);
    $('seek').disabled=false;
    mode(false); fit(); report();
  } catch(e) {
    if(!signal.aborted) error(e.message);
  } finally {
    if(job===controller) {job=null; $('busy').close();}
  }
}
function replace(files) {
  if(!dirty()||confirm('Discard unsaved edits and open another recording?')) load(files);
}
on('open',()=>{waiting=null;$('picker').click();});
on('openProject',()=>{waiting=null;$('projects').click();});
$('projects').onchange=e=>{
  if([...e.target.files].some(file=>/\.(zip|stk)$/i.test(file.name))) replace(e.target.files);
  else if(e.target.files.length) error('Select a SoundTaker ZIP, or a .stk file with its matching WAV.');
  e.target.value='';
};
on('transcribe',transcribe);
on('hear',hearSource);
$('picker').onchange=e=>{if(e.target.files.length) replace(e.target.files);e.target.value='';};
on('retry',()=>{$('problem').close();$('picker').click();});
on('example',()=>{waiting=null;replace([]);});
on('cancel',()=>{job?.abort();$('busy').close();});
$('busy').oncancel=()=>job?.abort();
window.ondragover=e=>{e.preventDefault(); if(!document.querySelector('dialog[open]')) $('drop').hidden=false;};
window.ondragleave=e=>{if(!e.relatedTarget) $('drop').hidden=true;};
window.ondrop=e=>{
  e.preventDefault(); $('drop').hidden=true;
  if(e.dataTransfer.files.length&&!document.querySelector('dialog[open]')) {waiting=null;replace(e.dataTransfer.files);}
};
window.onbeforeunload=e=>{if(dirty()){e.preventDefault();e.returnValue=true;}};
on('export',()=>$('formats').showModal());
on('save',()=>exportFile('project'));
on('saveAs',()=>{
  $('projectName').value=(doc.saveName||doc.name).replace(/\.[^.]+$/,'');
  $('rename').showModal();
  $('projectName').select();
});
$('nameForm').onsubmit=e=>{
  e.preventDefault();
  const value=$('projectName').value.trim();
  if(!value) { $('projectName').focus(); return; }
  doc.saveName=value+'.wav';
  $('rename').close();
  exportFile('project');
};
document.querySelectorAll('[data-format]').forEach(el=>el.onclick=()=>{
  $('formats').close(); exportFile(el.dataset.format);
});
on('help',()=>$('guide').showModal());
on('downloads',()=>$('apps').showModal());
on('play',()=>player?pause():play());
on('back',()=>seek(0));
on('stop',()=>{pause();seek(0);});
on('loop',()=>{loop=!loop;pressed('loop',loop);$('loop').textContent=loop?'Loop on':'Loop off';if(player) seek(pos);});
on('notes',()=>mode(true));
on('source',()=>mode(false));
on('in',()=>magnify(2));
on('out',()=>magnify(.5));
on('fit',fit);
on('higher',()=>{top+=4;draw();});
on('lower',()=>{top-=4;draw();});
on('undo',()=>restore(history,future));
on('redo',()=>restore(future,history));
on('prev',()=>select(index-1,true));
on('next',()=>select(index+1,true));
on('listen',()=>tone(current().m));
on('add',()=>add(pos,current()?.m??top-Math.floor(rows/2)));
on('delete',remove);
$('fields').onsubmit=applyFields;
$('seek').oninput=e=>seek(Number(e.target.value));
window.onkeydown=e=>{
  if(!doc||e.target.tagName==='INPUT'||document.querySelector('dialog[open]')||drag) return;
  if(e.ctrlKey||e.metaKey) {
    if(e.key.toLowerCase()==='z') $(e.shiftKey?'redo':'undo').click();
    else if(e.key.toLowerCase()==='s') $(e.shiftKey?'saveAs':'save').click();
    else if(e.key.toLowerCase()==='o') $(e.shiftKey?'openProject':'open').click();
    else if(e.key.toLowerCase()==='e') $('export').click();
    else if(e.key.toLowerCase()==='y') $('redo').click();
    else if(e.key==='ArrowLeft') $('prev').click();
    else if(e.key==='ArrowRight') $('next').click();
    else if(current()&&['ArrowUp','ArrowDown'].includes(e.key)) {
      change({m:clamp(current().m+(e.key==='ArrowUp'?1:-1),0,127)});
      tone(current().m);
    }
    else return;
  } else if(e.code==='Space'&&(!e.target.matches('button:focus-visible')||e.target.id==='play')) $('play').click();
  else if(e.key==='ArrowRight') $('next').click();
  else if(e.key==='ArrowLeft') $('prev').click();
  else if(e.key==='Delete') remove();
  else if(current()&&['ArrowUp','ArrowDown'].includes(e.key)) {
    change({m:clamp(current().m+(e.key==='ArrowUp'?1:-1),0,127)});
    tone(current().m);
  } else return;
  e.preventDefault();
};
new ResizeObserver(draw).observe($('grid'));

let installPrompt;
window.addEventListener('beforeinstallprompt',e=>{e.preventDefault();installPrompt=e;});
on('install',async()=>{
  if(installPrompt) {
    const prompt=installPrompt; installPrompt=null;
    try {await prompt.prompt();return;} catch {}
  }
  $('setup').showModal();
});
if('serviceWorker' in navigator) {
  navigator.serviceWorker.register('./sw.js').then(()=>navigator.serviceWorker.ready).then(()=>{
    $('offline').textContent='Ready offline. This device has saved the editor and pitch engine.';
  }).catch(()=>{$('offline').textContent='Offline storage unavailable. Keep this tab open while working.';});
} else $('offline').textContent='Offline storage unavailable in this browser.';
document.querySelectorAll('.needs,.transport button,.tools button,.monitor button,#vert button,#fields input,#seek').forEach(el=>el.disabled=true);
pressed('loop',false);
load();
